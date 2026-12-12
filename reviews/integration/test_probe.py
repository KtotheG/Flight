import unittest

from check_probe import verify_log


def capture():
    milestones = ['DHCP', 'RECONNECT', 'DNS', 'SNTP']
    lines = [name + '_PASS' for name in milestones]
    lines[2] += " 192.0.2.1"
    lines[3] += " epoch=1797044273"
    lines += [f'PROVIDER_PASS name={p} status=200 bytes=45' for p in ('AWC', 'IEM', 'ADSB')]
    lines += ['HTTPS_PASS', 'NETWORK_PASS']
    return '\n'.join('flight_net_probe: FLIGHT_PRODUCTION_' + row for row in lines)


class Probe(unittest.TestCase):
    def test_valid(self):
        self.assertEqual(verify_log(capture()), dict(AWC=45, IEM=45, ADSB=45))

    def test_transport_only(self):
        log = capture().replace('status=200 bytes=45', 'status=204 bytes=0', 1)
        self.assertEqual(verify_log(log)['AWC'], 'transport only')

    def test_invalid(self):
        for log in (capture().replace('bytes=45', 'bytes=0'),
                    capture().replace('RECONNECT_PASS', 'DHCP_PASS'),
                    capture().replace('192.0.2.1', 'invalid'),
                    capture().replace('epoch=', 'bad='),
                    capture().replace('name=IEM', 'name=AWC'),
                    capture() + '\nFirmware abort', capture() + '\n' + capture(),
                    capture() + '\nFLIGHT_PRODUCTION_NETWORK_FAIL'):
            with self.subTest(log=log), self.assertRaises(ValueError):
                verify_log(log)
