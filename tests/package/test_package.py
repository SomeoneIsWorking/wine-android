"""A packed file no longer names the home directory it was built under, and keeps its size."""

import unittest

from tools.wine_android.package import _homeless


class Homeless(unittest.TestCase):
    def test_both_encodings_at_the_same_length(self) -> None:
        home = "/home/someone"
        held = b"\0/home/someone/wine/a.c\0" + "/home/someone/b".encode("utf-16-le") + b"\1/homes"
        packed = _homeless(held, home)
        self.assertEqual(len(packed), len(held))
        self.assertNotIn(b"someone", packed)
        self.assertNotIn("someone".encode("utf-16-le"), packed)
        self.assertIn(b"/wine/a.c\0", packed)
        self.assertTrue(packed.endswith(b"\1/homes"))


if __name__ == "__main__":
    unittest.main()
