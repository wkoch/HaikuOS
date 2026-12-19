import unittest
from tools.compare import compare, compare_variants, input_status, gpu_status


class Comparison(unittest.TestCase):
    def test_bus_and_acpi(self):
        linux = 'PCI 8086:2723 class=028000\nUSB 1234:abCD\nACPI ELAN alias=acpi:ELAN:PNP0C50:'
        haiku = 'IDs do listdev\n8086:2723\n1234:abcd\nUSB\nACPI e drivers\nacpi/cid PNP0C50\n'
        rows = list(compare(linux, haiku))
        self.assertIn('PCI 8086:2723  ID presente', rows)
        self.assertIn('USB 1234:abCD  ID ausente no relatório', rows)
        self.assertIn('ACPI PNP0C50  presente', rows)

    def test_video_capacity(self):
        row = 'gpu_memory capacity_kib=524288 visible_kib=262144'
        self.assertIn('262144 KiB visíveis', next(gpu_status(row)))
        self.assertFalse(list(gpu_status(row.replace('262144', '900000'))))
        self.assertFalse(list(gpu_status(row+' extra')))

    def test_layout(self):
        row = 'gpu_layout source=mmhub window_mib=16 relocated=0'
        self.assertIn('posição inicial', next(gpu_status(row)))
        self.assertIn('deslocada', next(gpu_status(row[:-1]+'1')))
        self.assertIn('virtual', next(gpu_status(row.replace('mmhub', 'virtual'))))
        self.assertIn('indisponível', next(gpu_status('gpu_layout unavailable')))
        for invalid in (row+' extra', row.replace('16', '32'), row[:-1]+'2'):
            self.assertFalse(list(gpu_status(invalid)))

    def test_firmware_report(self):
        sample = 'gpu_firmware sdma=00000028 bytes=17152 vcn=08118012 bytes=406976 uploaded=0'
        self.assertIn('verificados', next(gpu_status(sample)))
        for bad in ('gpu_firmware unavailable', sample.replace('17152', '0'), sample+' extra'):
            self.assertIn('incompleta', next(gpu_status(bad)))

    def test_gpu_preparation(self):
        record = 'gpu_staging pages=34 runs=35 commands=1024 copy=65536 submitted=0'
        batch = record.replace('commands=1024 copy=65536', 'commands=2048 copy=67584')
        self.assertIn('duas regiões', next(gpu_status(batch)))
        self.assertFalse(list(gpu_status(batch.replace('67584','65536'))))
        report = ('gpu_pci 1002:1636 revision=198 mem=1 master=1\n'
                  'gpu_boot width=1920 height=1080 stride=7680 in_bar0=1\n'
                  'gpu_renderer llvmpipe (LLVM)\ngpu_gl_pixel ok\n' + record)
        rows = list(gpu_status(report))
        self.assertEqual(len(rows), 5)
        self.assertIn('OpenGL por software', rows)
        self.assertIn('sem envio à GPU', rows[-1])
        for invalid in (record + ' extra', record.replace('35', '36'),
                        record.replace('submitted=0', 'submitted=1')):
            self.assertEqual(list(gpu_status(invalid)), [])
        self.assertEqual(list(gpu_status('gpu_gl_pixel ok')), ['Leitura de pixel OpenGL confirmada'])

    def test_incomplete(self):
        with self.assertRaises(ValueError):
            list(compare('USB 1234:abcd', ''))


class VariantComparison(unittest.TestCase):
    @staticmethod
    def sample(experimental):
        return ('\nACPI e drivers\n'
                + ('drivers/input/i2c_hid/driver_v1\n' if experimental else '')
                + 'Dispositivos publicados\n/dev/input/mouse/ps2/0\n'
                + ('/dev/input/tablet/i2c/0\n' if experimental else '')
                + 'Pacotes\nhaiku-r1.hpkg\nprobook_tools-1.hpkg\n'
                + ('probook_i2c-1.hpkg\n' if experimental else ''))

    def test_new_node(self):
        rows = list(compare_variants(self.sample(False), self.sample(True)))
        self.assertIn('+ /dev/input/tablet/i2c/0', rows)
        self.assertIn('+ drivers/input/i2c_hid/driver_v1', rows)
        self.assertFalse(any('ps2' in row for row in rows))

    def test_package_without_driver(self):
        base = self.sample(False)
        rows = list(compare_variants(base, base + 'probook_i2c-1.hpkg\n'))
        self.assertTrue(any('não aparece' in line for line in rows))
        self.assertFalse(any('Novo caminho' in line for line in rows))

    def test_wrong_order_and_mismatched_versions(self):
        base, exp = self.sample(False), self.sample(True)
        for a, b in [(exp, base), (base, base), (base, exp.replace('r1', 'r2')), (base, '')]:
            with self.assertRaises(ValueError):
                list(compare_variants(a, b))

class InputCounters(unittest.TestCase):
    def test_per_device_and_per_node(self):
        data = ('ELAN /dev/input/mouse/i2c/0 04f3:312c reads=50 errors=1 empty=35 '
                'invalid=0 packets=14 dropped=0 delivered=0')
        self.assertIn('nenhuma entrega', next(input_status(data)))
        self.assertIn('14 entregas', next(input_status(data.replace('delivered=0', 'delivered=14'))))
        self.assertIn('nenhum pacote', next(input_status(data.replace('packets=14', 'packets=0'))))
        self.assertIn('indisponíveis', next(input_status('ELAN /dev/input/tablet/i2c/0 unavailable')))
        self.assertEqual(list(input_status(data + ' PRIVATE')), [])
        touch = 'ELAN-touch /dev/input/tablet/i2c/2 04f3:2ad8 slots=10 other_slot=4'
        self.assertEqual(list(input_status(touch)), [touch])
        for bad in (touch.replace('slots=10', 'slots=0'), touch.replace('slots=10', 'slots=17'),
                    touch + ' PRIVATE'):
            self.assertEqual(list(input_status(bad)), [])
