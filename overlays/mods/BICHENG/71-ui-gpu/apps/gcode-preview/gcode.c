#include "gcode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <sys/stat.h>
#include <limits.h>
/* CPU vertices, progress index and GPU copy share a bounded geometry budget. */
#define MODEL_BUDGET (128u * 1024u * 1024u)
#define VERTEX_BYTES (2 * sizeof(Vertex) + sizeof(uint64_t) / 2)
#define LAYER_BYTES (sizeof(size_t) + sizeof(float))
static const uint8_t colors[4][4]={{180,190,205,255},{246,196,65,255},{65,177,240,255},{255,86,63,255}};
void gcode_free(Model *m) {free(m->vertices);free(m->line_end);free(m->layer_end);free(m->layer_z);memset(m,0,sizeof(*m));}
void gcode_progress(const Model *m,uint64_t position,size_t *completed,unsigned *layer) {
    size_t lo=0,hi=m->count/2;
    while(lo<hi){size_t mid=lo+(hi-lo)/2;if(m->line_end[mid]<=position)lo=mid+1;else hi=mid;}
    *completed=lo*2;unsigned a=0,b=m->layers;
    while(a<b){unsigned mid=a+(b-a)/2;if(m->layer_end[mid]<*completed)a=mid+1;else b=mid;}
    *layer=a<m->layers?a:(m->layers?m->layers-1:0);
}
static int fail(Model *m,const char *text) {snprintf(m->error,sizeof(m->error),"%s",text);return -1;}
static int segment(Model *m,const double *a,const double *b,unsigned tool,int new_layer,
                   int counting,size_t budget,unsigned *layer_capacity) {
    if(m->count+2>(budget-(size_t)m->layers*LAYER_BYTES)/VERTEX_BYTES)
        return fail(m,"模型超出预览内存预算");
    if(!m->layers||new_layer) {
        if(m->layers==UINT_MAX||(size_t)(m->layers+1)*LAYER_BYTES>
           budget-(m->count+2)*VERTEX_BYTES)return fail(m,"模型超出预览内存预算");
        if(!counting){
            if(m->layers>=*layer_capacity)return fail(m,"读取期间文件已改变");
            m->layer_z[m->layers]=(float)b[2];
            m->layer_end[m->layers]=m->count;
        }
        m->layers++;
        if(counting&&m->layers>*layer_capacity)*layer_capacity=m->layers;
    }
    if(counting){m->count+=2;if(m->count>m->capacity)m->capacity=m->count;return 0;}
    if(m->count+2>m->capacity)return fail(m,"读取期间文件已改变");
    m->tools_used|=1u<<tool;
    for(int j=0;j<2;j++) {
        const double *p=j?b:a;
        Vertex *v=&m->vertices[m->count++];
        v->x=p[0];v->y=p[1];v->z=p[2];memcpy(v->color,colors[tool],4);
        for(int k=0;k<3;k++) {if(p[k]<m->min[k])m->min[k]=p[k];if(p[k]>m->max[k])m->max[k]=p[k];}
    }
    m->layer_end[m->layers-1]=m->count;
    return 0;
}
static int parse(Model *m,FILE *f,const atomic_uint *generation,unsigned expected,
                 int counting,size_t budget,unsigned *layer_capacity) {
    for(int k=0;k<3;k++){m->min[k]=INFINITY;m->max[k]=-INFINITY;}
    double pos[3]={0},offset[3]={0},extrusion=0,unit=1,layer_z=-INFINITY;
    int relative=0,relative_e=0,plane=17,arc_absolute=0,explicit_layers=0,pending_layer=0;
    unsigned tool=0;int result=0;char line[16384];unsigned lines=0;
    while(fgets(line,sizeof(line),f)) {
        if((++lines&1023)==0 && generation && atomic_load(generation)!=expected){result=fail(m,"已取消");break;}
        if(!strchr(line,'\n')&&!feof(f)){
            if(line[0]!=';'){result=fail(m,"G-code 行过长");break;}
            int c;while((c=fgetc(f))!=EOF&&c!='\n'){}
        }
        char *p=line;while(isspace((unsigned char)*p))p++;
        if(!strncmp(p,";LAYER_CHANGE",13)||!strncmp(p,";LAYER:",7)){
            if(!explicit_layers){
                m->count=0;m->layers=0;m->tools_used=0;
                for(int k=0;k<3;k++){m->min[k]=INFINITY;m->max[k]=-INFINITY;}
            }
            explicit_layers=1;pending_layer=1;continue;
        }
        if(*p==';'||!*p)continue;
        if(*p=='N'){p++;strtol(p,&p,10);while(isspace((unsigned char)*p))p++;}
        if(*p!='G'&&*p!='M'&&*p!='T')continue;
        int tool_command=*p=='T';
        double val[26]={0};unsigned present=0;int motion=-1,setpos=0;
        while(*p&&*p!=';'&&*p!='*') {
            if(*p=='('){while(*p&&*p!=')')p++;if(*p)p++;continue;}
            if(!isalpha((unsigned char)*p)){p++;continue;}
            int key=toupper((unsigned char)*p++)-'A';
            while(isspace((unsigned char)*p))p++;
            char *end,*limit=p;
            if(*limit=='+'||*limit=='-')limit++;
            while(isdigit((unsigned char)*limit)||*limit=='.')limit++;
            if(limit==p){
                if(motion>=0&&strchr("XYZEIJR",'A'+key))result=fail(m,"无效的 G-code 数值");
                break;
            }
            char saved=*limit;*limit=0;double v=strtod(p,&end);*limit=saved;
            if(end!=limit){result=fail(m,"无效的 G-code 数值");break;}p=limit;
            if(!isfinite(v)){result=fail(m,"无效的 G-code 坐标");break;}
            if(key=='G'-'A'){
                if(v==0||v==1||v==2||v==3)motion=(int)v;
                else if(v==90)relative=0;else if(v==91)relative=1;
                else if(v==90.1)arc_absolute=1;else if(v==91.1)arc_absolute=0;
                else if(v==92)setpos=1;else if(v==20)unit=25.4;else if(v==21)unit=1;
                else if(v==17||v==18||v==19)plane=(int)v;
            } else if(key=='M'-'A') {if(v==82)relative_e=0;else if(v==83)relative_e=1;}
            else if(key=='T'-'A'&&tool_command) {if(v>=0&&v<4&&v==(int)v)tool=(unsigned)v;else {result=fail(m,"不支持的打印头编号");break;}}
            else {val[key]=v;present|=1u<<key;}
        }
        if(result)break;
        if(setpos) {
            for(int k=0;k<3;k++)if(present&(1u<<('X'+k-'A')))offset[k]=pos[k]-val['X'+k-'A']*unit;
            if(present&(1u<<('E'-'A')))extrusion=val['E'-'A']*unit;
            continue;
        }
        if(motion<0)continue;
        double next[3];memcpy(next,pos,sizeof(pos));
        for(int k=0;k<3;k++)if(present&(1u<<('X'+k-'A')))next[k]=(relative?pos[k]:offset[k])+val['X'+k-'A']*unit;
        double e=extrusion;
        if(present&(1u<<('E'-'A')))e=(relative_e?extrusion:0)+val['E'-'A']*unit;
        int draw=e>extrusion+1e-7;
        for(int k=0;k<3;k++)if(fabs(next[k])>10000){result=fail(m,"G-code 坐标超出预览范围");break;}
        if(result)break;
        int new_layer=explicit_layers?pending_layer:(next[2]>layer_z+0.01);
        size_t before=m->count;
        if(draw&&(motion==2||motion==3)) {
            if(plane!=17||arc_absolute){result=fail(m,"不支持此圆弧坐标模式");break;}
            double cx=pos[0]+val['I'-'A']*unit,cy=pos[1]+val['J'-'A']*unit;
            if(present&(1u<<('R'-'A'))) {
                double r=val['R'-'A']*unit,dx=next[0]-pos[0],dy=next[1]-pos[1],d=hypot(dx,dy);
                if(d<1e-6||d>2*fabs(r)){result=fail(m,"无效的圆弧半径");break;}
                double h=sqrt(fmax(0,r*r-d*d/4))*(motion==2?-1:1)*(r<0?-1:1);
                cx=(pos[0]+next[0])/2-dy/d*h;cy=(pos[1]+next[1])/2+dx/d*h;
            }
            double r=hypot(pos[0]-cx,pos[1]-cy),start=atan2(pos[1]-cy,pos[0]-cx),sweep=atan2(next[1]-cy,next[0]-cx)-start;
            if(motion==2){if(sweep>=-1e-9)sweep-=2*M_PI;}else if(sweep<=1e-9)sweep+=2*M_PI;
            if(r<1e-6||fabs(hypot(next[0]-cx,next[1]-cy)-r)>0.1){result=fail(m,"无效的圆弧");break;}
            int n=(int)ceil(fabs(sweep)*sqrt(r/0.08));if(n<2)n=2;if(n>8192){result=fail(m,"圆弧过大");break;}
            double a[3];memcpy(a,pos,sizeof(a));
            for(int i=1;i<=n;i++){
                double t=(double)i/n,b[3]={cx+r*cos(start+sweep*t),cy+r*sin(start+sweep*t),pos[2]+(next[2]-pos[2])*t};
                if(i==n)memcpy(b,next,sizeof(b));
                if(segment(m,a,b,tool,new_layer&&i==1,counting,budget,layer_capacity)){result=-1;break;}memcpy(a,b,sizeof(a));
            }
        } else if(draw&&hypot(next[0]-pos[0],next[1]-pos[1])>1e-6)
            result=segment(m,pos,next,tool,new_layer,counting,budget,layer_capacity);
        if(result)break;
        if(m->count>before){
            if(!counting){
                off_t end=ftello(f);if(end<0){result=fail(m,"无法读取文件位置");break;}
                for(size_t i=before/2;i<m->count/2;i++)m->line_end[i]=(uint64_t)end;
            }
            pending_layer=0;layer_z=next[2];
        }
        memcpy(pos,next,sizeof(pos));extrusion=e;
    }
    if(ferror(f))result=fail(m,"读取文件失败");
    if(!result&&!m->count)result=fail(m,"文件没有可显示的挤出路径");
    return result;
}
static size_t model_budget(void) {
    size_t budget=MODEL_BUDGET;
    FILE *f=fopen("/proc/meminfo","r");
    if(f){
        char line[256];unsigned long long kb;
        while(fgets(line,sizeof(line),f))if(sscanf(line,"MemAvailable: %llu kB",&kb)==1){
            if(kb<MODEL_BUDGET/256)budget=(size_t)kb*256;
            break;
        }
        fclose(f);
    }
    return budget;
}
static int same_file(const struct stat *a,const struct stat *b) {
    return a->st_size==b->st_size&&a->st_mtim.tv_sec==b->st_mtim.tv_sec&&
        a->st_mtim.tv_nsec==b->st_mtim.tv_nsec&&a->st_ctim.tv_sec==b->st_ctim.tv_sec&&
        a->st_ctim.tv_nsec==b->st_ctim.tv_nsec;
}
int gcode_load(Model *m,const char *path,const atomic_uint *generation,unsigned expected) {
    gcode_free(m);
    FILE *f=fopen(path,"r");if(!f)return fail(m,"无法打开 G-code 文件");
    struct stat before,after;
    int result=0;size_t budget=model_budget();
    if(fstat(fileno(f),&before)||!S_ISREG(before.st_mode))result=fail(m,"无法读取 G-code 文件");
    /* Count first: exact allocation avoids growth peaks and arbitrary file/segment limits. */
    unsigned layer_capacity=0;
    if(!result)result=parse(m,f,generation,expected,1,budget,&layer_capacity);
    unsigned layers=m->layers;size_t count=m->count;
    if(!result&&m->capacity*VERTEX_BYTES+(size_t)layer_capacity*LAYER_BYTES>budget)
        result=fail(m,"模型超出预览内存预算");
    if(!result&&(fstat(fileno(f),&after)||!same_file(&before,&after)))result=fail(m,"读取期间文件已改变");
    if(!result&&(generation&&atomic_load(generation)!=expected))result=fail(m,"已取消");
    if(!result){
        m->vertices=malloc(m->capacity*sizeof(Vertex));m->line_end=malloc(m->capacity/2*sizeof(uint64_t));
        m->layer_end=malloc(layer_capacity*sizeof(size_t));m->layer_z=malloc(layer_capacity*sizeof(float));
        if(!m->vertices||!m->line_end||!m->layer_end||!m->layer_z)result=fail(m,"内存不足");
    }
    if(!result&&fseeko(f,0,SEEK_SET))result=fail(m,"无法读取文件位置");
    if(!result){
        m->count=0;m->layers=0;
        result=parse(m,f,generation,expected,0,budget,&layer_capacity);
        if(!result&&(m->count!=count||m->layers!=layers||fstat(fileno(f),&after)||!same_file(&before,&after)))
            result=fail(m,"读取期间文件已改变");
    }
    fclose(f);
    if(result){
        char error[sizeof(m->error)];memcpy(error,m->error,sizeof(error));
        gcode_free(m);memcpy(m->error,error,sizeof(error));
    }
    return result;
}
