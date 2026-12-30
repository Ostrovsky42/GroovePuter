"""Offline contract examples. Synthetic bytes only. No device access."""
import unittest

REQ = bytes.fromhex("F0 43 30 7F 1C 0C")
REP = bytes.fromhex("F0 43 10 7F 1C 0C")
END = bytes([247])
NOTE = bytes.fromhex("00 3C 00 3C 64 40 00 78")


def address(part, index):
    if part not in range(3) or index not in range(128):
        raise ValueError("unsupported address")
    return bytes([0x75, part << 4, index])


def decode(frame, expected):
    if frame is None:
        raise TimeoutError
    prefix = REP + expected
    if not frame.startswith(prefix) or not frame.endswith(END):
        raise ValueError("frame")
    data = frame[len(prefix):-1]
    if not data:
        return None
    if len(data) != 8 or data[2] or max(data) > 127:
        raise ValueError("unsupported")
    return data


def change_gate(data, steps):
    # Arithmetic only. Device range and neighbour checks belong to the session.
    gate = 128 * data[6] + data[7] + 120 * steps
    if not 1 <= gate <= 16383:
        raise ValueError("gate")
    return data[:6] + bytes(divmod(gate, 128))


def packets(frame):
    result = []
    while len(frame) > 3:
        result.append(bytes([4]) + frame[:3])
        frame = frame[3:]
    return result + [bytes([4 + len(frame)]) + frame.ljust(3, b"\0")]


class Contract(unittest.TestCase):
    def test_address(self):
        self.assertEqual(address(0, 0), bytes.fromhex("75 00 00"))
        self.assertEqual(address(1, 15), bytes.fromhex("75 10 0F"))
        self.assertEqual(address(2, 127), bytes.fromhex("75 20 7F"))
        for args in [(7, 0), (0, 128), (0, -1)]:
            self.assertRaises(ValueError, address, *args)

    def test_usb(self):
        self.assertEqual(packets(REQ + address(0, 0) + END), [
            bytes.fromhex(s) for s in
            ("04 F0 43 30", "04 7F 1C 0C", "04 75 00 00", "05 F7 00 00")])
        self.assertEqual(packets(REP + address(0, 0) + NOTE + END)[-1],
                         bytes.fromhex("07 00 78 F7"))
        self.assertEqual(packets(REP + bytes.fromhex("01 10 20 00 F7"))[-1],
                         bytes.fromhex("06 00 F7 00"))

    def test_read(self):
        a = address(0, 0)
        self.assertEqual(decode(REP + a + NOTE + END, a), NOTE)
        self.assertIsNone(decode(REP + a + END, a))
        self.assertRaises(TimeoutError, decode, None, a)
        for bad in [REP + a + NOTE, REQ + a + END,
                    REP + address(0, 1) + END, REP + a + NOTE + b"\0" + END,
                    REP + a + bytes.fromhex("00 3C 01 3C 64 40 00 78 F7"),
                    REP + a + NOTE[:-1] + bytes([128, 247])]:
            self.assertRaises(ValueError, decode, bad, a)

    def test_gate(self):
        self.assertEqual(change_gate(NOTE, 1), bytes.fromhex("00 3C 00 3C 64 40 01 70"))
        for value in range(1, 16384 - 120):
            raw = NOTE[:6] + bytes(divmod(value, 128))
            changed = change_gate(raw, 1)
            self.assertEqual(changed[:6], raw[:6])
            self.assertEqual(change_gate(changed, -1), raw)
        self.assertRaises(ValueError, change_gate, NOTE, -1)
        self.assertRaises(ValueError, change_gate, NOTE[:6] + bytes([127, 127]), 1)


if __name__ == "__main__":
    unittest.main()
