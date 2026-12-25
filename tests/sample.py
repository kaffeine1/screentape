# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
"""La ripresa originale: e' nel repository ma non nell'archivio di `make dist`."""
import os
import unittest

from screentape.parse import load

SAMPLE = os.path.join(os.path.dirname(__file__), 'samples', 'natale.dat')


def sample():
    if not os.path.exists(SAMPLE):
        raise unittest.SkipTest('manca tests/samples/natale.dat')
    return load(SAMPLE)
