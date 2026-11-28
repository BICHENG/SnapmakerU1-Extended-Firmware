import copy
import importlib.util
import io
import json
from pathlib import Path
import tempfile
import types
import unittest
from unittest.mock import patch

OVERLAY = Path(__file__).resolve().parents[1]


def module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


driver = module('native_curves', OVERLAY / 'root/home/lava/klipper/klippy/extras/fan_curves.py')
api = module('profile_editor', OVERLAY.parent /
             '02-firmware-config/root/usr/local/bin/fan_curves.py')


class WebRequest:
    def __init__(self, document):
        self.document = document
        self.reply = None

    def get(self, name, default=None):
        assert name == 'config'
        return self.document

    def send(self, reply):
        self.reply = reply


class Fan:
    def __init__(self, name):
        self.fan_name = name
        self.heater_temp = 45
        self.original_fan_speed = .8
        self.probe_speed = .3
        self.last_speed = .8
        self.current_stepped_index = 7
        self.current_curve_speed = .8
        self.current_curve_temp = 240

    def reset_curve_state(self):
        self.current_curve_speed = self.current_curve_temp = 0


class LiveCurvesTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.active = Path(self.folder.name) / 'active.json'
        self.active.write_text('{"version":1,"profile":"stock"}')
        settings = {'ACTIVE_PATH': str(self.active), 'CONFIG_DIR': self.folder.name,
                    'PROFILE_DIR': str(Path(self.folder.name) / 'profiles')}
        for key, value in settings.items():
            context = patch.object(api, key, value)
            context.start()
            self.addCleanup(context.stop)
        context = patch.object(driver, 'FAN_CURVES_PATH', str(self.active))
        context.start()
        self.addCleanup(context.stop)
        self.endpoints = {}
        webhooks = types.SimpleNamespace(register_endpoint=lambda name, handler:
                                         self.endpoints.update({name: handler}))
        self.klipper_state = 'ready'
        printer = types.SimpleNamespace(
            lookup_object=lambda name: webhooks if name == 'webhooks'
            else self.fail('Unexpected printer access: ' + name),
            get_state_message=lambda: ('', self.klipper_state))
        self.config = types.SimpleNamespace(get_printer=lambda: printer)
        self.controller = driver.FanCurves(self.config)
        self.fans = [Fan(name) for name in ['power_fan', 'fan0', 'fan1', 'fan2', 'fan3']]
        for fan in self.fans:
            self.controller.register(fan)
        self.document = {'version': 1, 'profile': 'quiet', 'curves': {
            'power': [[45, .3], [260, .6]], 'nozzle': [[45, .2], [260, .8]]}}

    def request(self, document):
        request = WebRequest(document)
        self.endpoints['fan_curves/apply'](request)
        self.assertIsNotNone(request.reply)
        return request.reply

    def apply(self, document):
        reply = self.request(document)
        self.assertTrue(reply['applied'], reply)
        return reply

    def test_apply_all_fans_and_restore_after_startup(self):
        self.apply(self.document)
        self.assertEqual(json.loads(self.active.read_text()), self.document)
        self.assertEqual(self.fans[0].fan_curve['points'], [(45., .3), (260., .6)])
        for fan in self.fans[1:]:
            self.assertEqual(fan.fan_curve['points'], [(45., .2), (260., .8)])
        boot = driver.FanCurves(self.config)
        fan = Fan('fan0')
        boot.register(fan)
        self.assertEqual(fan.fan_curve, self.fans[1].fan_curve)

    def test_invalid_nozzle_leaves_power_and_every_other_fan_unchanged(self):
        self.apply(self.document)
        before = self.active.read_bytes()
        values = [fan.fan_curve for fan in self.fans]
        invalid = copy.deepcopy(self.document)
        invalid['curves']['power'][0][1] = .5
        invalid['curves']['nozzle'][0][1] = float('nan')
        reply = self.request(invalid)
        self.assertFalse(reply['applied'])
        self.assertIn('unchanged', reply['error'])
        self.assertEqual(self.active.read_bytes(), before)
        self.assertEqual([fan.fan_curve for fan in self.fans], values)

    def test_persistence_failure_does_not_change_running_curves(self):
        before = self.active.read_bytes()
        with patch.object(driver.os, 'replace', side_effect=OSError('disk error')):
            reply = self.request(self.document)
        self.assertFalse(reply['applied'])
        self.assertIn('unchanged', reply['error'])
        self.assertEqual(self.active.read_bytes(), before)
        self.assertTrue(all(fan.fan_curve is None for fan in self.fans))
        self.assertEqual(list(Path(self.folder.name).glob('.fan-curves-*')), [])

    def test_probe_override_and_faulty_toolhead_remain_in_control(self):
        self.fans[-1].heater_temp = 999
        self.apply(self.document)
        self.assertIsNone(self.fans[-1].fan_curve)
        for fan in self.fans:
            self.assertEqual((fan.original_fan_speed, fan.probe_speed), (.8, .3))
            self.assertEqual((fan.last_speed, fan.current_stepped_index), (-1, -1))
            self.assertEqual(fan.current_curve_speed, 0)
        self.apply({'version': 1, 'profile': 'stock'})
        self.assertTrue(all(fan.fan_curve is None for fan in self.fans))

    def test_invalid_requests_return_errors_without_raising_printer_errors(self):
        before = self.active.read_bytes()
        overflow = copy.deepcopy(self.document)
        overflow['curves']['nozzle'][0][1] = 10 ** 400
        for document in [None, [], {'version': 2}, overflow,
                         dict(self.document, profile='x' * 16384)]:
            with self.subTest(document=str(document)[:80]):
                self.assertFalse(self.request(document)['applied'])
        self.assertEqual(self.active.read_bytes(), before)

    def test_unready_printer_rejects_apply(self):
        before = self.active.read_bytes()
        for state in ['startup', 'shutdown', 'error']:
            self.klipper_state = state
            self.assertFalse(self.request(self.document)['applied'])
        self.assertEqual(self.active.read_bytes(), before)

    def test_save_does_not_apply_and_unknown_endpoint_never_restarts(self):
        api.create_profile('quiet')
        before = self.active.read_bytes()
        api.save_profile('quiet', self.document['curves'])
        self.assertEqual(self.active.read_bytes(), before)
        error = api.urllib.error.HTTPError('http://localhost', 404, 'Not found', {}, None)
        with patch.object(api.urllib.request, 'urlopen', side_effect=error) as call:
            with self.assertRaisesRegex(api.FanCurveError, 'does not support'):
                api.apply_profile('quiet')
        self.assertEqual(call.call_count, 1)
        self.assertEqual(self.active.read_bytes(), before)

    def transport(self, request, **kwargs):
        self.assertTrue(request.full_url.endswith('/printer/fan_curves/apply'))
        self.assertEqual(request.method, 'POST')
        reply = self.request(json.loads(request.data)['config'])
        return io.BytesIO(json.dumps({'result': reply}).encode())

    def test_editor_apply_and_active_delete_use_native_endpoint(self):
        api.create_profile('quiet')
        with patch.object(api.urllib.request, 'urlopen', side_effect=self.transport):
            api.apply_profile('quiet', self.document['curves'])
            self.assertEqual(api.current_profile(), 'quiet')
            self.assertIsNotNone(self.fans[0].fan_curve)
            api.delete_profile('quiet')
        self.assertEqual(api.current_profile(), 'stock')
        self.assertTrue(all(fan.fan_curve is None for fan in self.fans))

    def test_lost_acknowledgement_does_not_roll_back_successful_apply(self):
        def lost_reply(request, **kwargs):
            self.transport(request, **kwargs)
            raise TimeoutError('reply lost')
        api.create_profile('quiet')
        with patch.object(api.urllib.request, 'urlopen', side_effect=lost_reply):
            with self.assertRaisesRegex(api.FanCurveError, 'not confirmed'):
                api.apply_profile('quiet', self.document['curves'])
        self.assertEqual(api.current_profile(), 'quiet')
        self.assertIsNotNone(self.fans[0].fan_curve)


if __name__ == '__main__':
    unittest.main()
