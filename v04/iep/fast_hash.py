"""Rotation-compatible legacy perceptual fingerprint using the lowest DCT coefficients."""
import math
import numpy as np
from PIL import Image

# Calculate weights with the same scalar libm operations as the original indexer.
_WEIGHTS = np.array([
    [math.cos((math.pi / 32) * (i + 0.5) * k) for i in range(32)]
    for k in range(8)
], dtype=np.float64)
_SCALES = np.array([math.sqrt(1 / 32)] + [math.sqrt(2 / 32)] * 7)


def _low_frequency(rows):
    products = rows[:, None, :] * _WEIGHTS
    # Preserve scalar addition order. BLAS and pairwise reductions can change bits near the median.
    return products.cumsum(axis=2)[:, :, -1] * _SCALES


def fingerprint(image):
    small = image.convert("L").resize((32, 32), Image.Resampling.LANCZOS)
    rows = _low_frequency(np.asarray(small, dtype=np.float64))
    coefficients = _low_frequency(rows.T).T.ravel()[1:]
    bits = coefficients > np.median(coefficients)
    return int.from_bytes(np.packbits(np.r_[False, bits]).tobytes(), "big")
