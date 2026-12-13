import unittest
from tools.compare import compare


class Comparison(unittest.TestCase):
    def test_bus_and_acpi(self):
        linux = 'PCI 8086:2723 class=028000\nUSB 1234:abCD\nACPI ELAN alias=acpi:ELAN:PNP0C50:'
        haiku = 'IDs do listdev\n8086:2723\n1234:abcd\nUSB\nACPI e drivers\nacpi/cid PNP0C50\n'
        rows = list(compare(linux, haiku))
        self.assertIn('PCI 8086:2723  ID presente', rows)
        self.assertIn('USB 1234:abCD  ID ausente no relatório', rows)
        self.assertIn('ACPI PNP0C50  presente', rows)

    def test_incomplete(self):
        with self.assertRaises(ValueError):
            list(compare('USB 1234:abcd', ''))
