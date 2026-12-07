"""Qualify the wired single-phase CT on the spare against an independent dummy grid."""
import argparse
import hashlib
import json
import struct
import sys
import time
from pathlib import Path

import requests
from requests.auth import HTTPDigestAuth

from dummy import dummy as verify_dummy, eventually

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from export_compatibility import MAGIC, Reader
from prepare_veconfigure import _section


def sensor_image(original, enabled):
    """Change just setting 60 bit 6 in the labelled dummy's checksummed backup."""
    file = Reader(original)
    assert file.blob() == MAGIC
    file.section(b'Mk2vscInfo')
    schema = file.section(b'BareSettingInfo')
    section_start = file.offset
    unit = file.section(b'BareSettingData')
    assert file.remaining == 0
    schema.take(9)
    descriptors = schema.blob(1920)
    assert struct.unpack_from('<H', descriptors, 60 * 10 + 8)[0] & 64
    version = unit.number(4)
    assert version in (2, 3)
    unit.take(8 + (1 if version == 2 else 3) + 4)
    unit.blob(6)
    unit.take(10)
    assert unit.blob() == b'HQ00000DUMY'
    for _ in range(unit.number(2)):
        unit.blob(8)
    unit.take(16)
    assert unit.number(2) == 384
    offset = unit.offset + 60 * 2
    body = bytearray(unit.data)
    word, = struct.unpack_from('<H', body, offset)
    struct.pack_into('<H', body, offset, (word & ~64) | (64 if enabled else 0))
    rebuilt = bytearray(original[:section_start])
    _section(rebuilt, b'BareSettingData', body)
    return bytes(rebuilt)


def main(args):
    controller = requests.Session()
    controller.trust_env = False
    controller.headers['Origin'] = args.controller
    fixture = requests.Session()
    fixture.trust_env = False
    fixture.auth = HTTPDigestAuth('bench', args.dummy_password.read_text().strip())

    def request(session, url, fields=None):
        response = session.request('GET' if fields is None else 'POST', url, data=fields,
                                   timeout=10, allow_redirects=False)
        response.raise_for_status()
        value = response.json()
        if value.get('ok') is False:
            raise RuntimeError(value.get('error') or value.get('why'))
        return value

    def api(name, fields=None):
        return request(controller, args.controller + '/api/' + name, fields)

    def read_fixture():
        return request(fixture, args.dummy + '/api/log')

    def image():
        response = fixture.get(args.dummy + '/api/settings.rvsc', timeout=10, allow_redirects=False)
        response.raise_for_status()
        return response.content

    def apply_image(data):
        if image() != data:
            response = fixture.post(args.dummy + '/api/settings', timeout=15, allow_redirects=False,
                                    files={'settings':('bench.rvsc',data,'application/octet-stream')})
            response.raise_for_status()
            assert response.json()['ok'] and image() == data, 'Dummy image readback failed'

    def set_fixture(ct, load_w, pv_w):
        fields = dict(ct=ct, load_w=load_w, pv_w=pv_w)
        request(fixture, args.dummy + '/api/grid-fixture', fields)
        got = read_fixture()['grid_fixture']
        assert all(got[k] == v for k, v in fields.items())

    def apply(fields):
        api('ess', fields)
        actual = api('ess')['settings']
        assert all(actual[k] == v for k, v in fields.items()), (fields, actual)

    request(controller, args.controller + '/login', {'password':args.owner.read_text().strip()})
    assert api('system')['controller'] == '80456b58f330', 'Expected the labelled spare'
    verify_dummy(args.dummy)
    baseline = api('ess')['settings']
    log = read_fixture()
    original = log['grid_fixture']
    original_image = image()
    ct_off = sensor_image(original_image, False)
    ct_on = sensor_image(original_image, True)
    output_load = log['items'][0]['summary']['load_w']
    assert log['operating']['grid_connected'] and output_load < 1000
    assert all(not s['on'] for s in baseline['schedules']), 'Run on an unscheduled bench'
    setup = dict(run=1, mode=1, grid_ct=1, block_grid_charge=1, grid_setpoint=0,
                 max_charge=3000, max_discharge=3500, max_import=-1, max_feed_in=-1)
    result = {'controller':'80456b58f330', 'firmware':api('firmware')['build'],
              'dummy':log['image']['serial'], 'ac_out_load_w':output_load,
              'tolerance_w':30, 'hold_seconds':5,
              'original_settings_sha256':hashlib.sha256(original_image).hexdigest(), 'cases':[]}

    def settle(name, grid, battery, verify_dashboard=True):
        case = {'name':name, 'expected_grid_import_w':grid, 'expected_converter_charge_w':battery,
                'samples':[]}
        result['cases'].append(case)
        start = time.monotonic()
        first = None
        while time.monotonic() - start < 60:
            log = read_fixture()
            v = log['grid_fixture']
            d = api('diagnostics')
            t = time.monotonic() - start
            measured = -d['acin_w'][0]
            sample = dict(t=round(t,2), grid=v['grid_import_w'], battery=v['converter_charge_w'],
                          dashboard=measured, command=d['ess']['setpoint_w'], flags=log['operating']['ess_flags'])
            case['samples'].append(sample)
            fresh = d['acin_w'][1] < 3 and d['inverter_w'][1] < 3
            ok = (log['operating']['grid_connected'] and d['ess']['ctl']=='writing' and d['ess']['charge_inhibited']
                  and log['items'][0]['summary']['load_w'] == output_load
                  and abs(sample['grid'] - grid) <= 30 and abs(sample['battery'] - battery) <= 30
                  and fresh and abs(d['inverter_w'][0] - battery) <= 30
                  and (not verify_dashboard or abs(measured - grid) <= 30))
            if ok:
                if first is None:
                    first = t
                elif t - first >= result['hold_seconds']:
                    case.update(settled_s=round(first,2), passed=True)
                    print(name, 'settled', case['settled_s'], 's', sample, flush=True)
                    return
            else:
                first = None
            time.sleep(.35)
        raise RuntimeError(f'{name} did not settle: {case["samples"][-3:]}')

    try:
        # Negative control: bypass loads are invisible to the internal CT.
        apply_image(ct_off)
        apply({**setup, 'grid_ct':0})
        set_fixture(0, 1200, 0)
        settle('Internal CT, bypass load', 1200, -output_load, False)
        set_fixture(1, 1200, 0)
        apply({'grid_ct':1})
        unconfigured = eventually(lambda:api('ess')['status'], lambda s:
            s['why']=='Enable External current sensor connected in VEConfigure' and s['multi_flags'] >= 0
            and s['multi_flags'] & 3 == 3)
        result['unconfigured_sensor'] = {'why':unconfigured['why'], 'inverter_flags':unconfigured['multi_flags']}
        print('Unconfigured inverter CT detected, charge and discharge inhibited', flush=True)
        apply_image(ct_on)
        settle('Grid CT, appliance load', 0, -1200-output_load)
        set_fixture(1, 1200, 2400)
        surplus = 1200 - output_load
        settle('Grid CT, surplus PV', 0, surplus)
        apply({'max_charge':400})
        settle('Charge limit leaves surplus at grid', 400-surplus, 400)
        apply({'max_charge':3000, 'grid_setpoint':700})
        set_fixture(1, 0, 0)
        settle('Import target cannot charge from grid', output_load, 0)
    finally:
        try:
            set_fixture(original['ct'], original['load_w'], original['pv_w'])
        finally:
            try:
                apply({k:baseline[k] for k in setup})
            finally:
                apply_image(original_image)
                result['restored'] = (api('ess')['settings']==baseline and image()==original_image and all(
                    read_fixture()['grid_fixture'][k]==original[k] for k in ('ct','pv_w','load_w')))
                args.output.write_text(json.dumps(result,indent=2)+'\n')
        assert result['restored']


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('controller','dummy'):
        parser.add_argument('--'+key, required=True)
    for key in ('owner','dummy-password','output'):
        parser.add_argument('--'+key, type=Path, required=True)
    main(parser.parse_args())
