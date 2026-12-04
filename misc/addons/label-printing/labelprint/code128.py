# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
"""Code 128 (ISO/IEC 15417), code set B, with its check symbol.

Returns the bar widths in modules, alternating bar and space, starting with
a bar, quiet zones not included. Code set B covers ASCII 32..127, which is
what device tags, terminal and wire numbers use.
"""

# the 107 symbol patterns, values 0..106 (106 = stop, 7 elements)
PATTERNS = [
    "212222", "222122", "222221", "121223", "121322", "131222", "122213", "122312", "132212", "221213",
    "221312", "231212", "112232", "122132", "122231", "113222", "123122", "123221", "223211", "221132",
    "221231", "213212", "223112", "312131", "311222", "321122", "321221", "312212", "322112", "322211",
    "212123", "212321", "232121", "111323", "131123", "131321", "112313", "132113", "132311", "211313",
    "231113", "231311", "112133", "112331", "132131", "113123", "113321", "133121", "313121", "211331",
    "231131", "213113", "213311", "213131", "311123", "311321", "331121", "312113", "312311", "332111",
    "314111", "221411", "431111", "111224", "111422", "121124", "121421", "141122", "141221", "112214",
    "112412", "122114", "122411", "142112", "142211", "241211", "221114", "413111", "241112", "134111",
    "111242", "121142", "121241", "114212", "124112", "124211", "411212", "421112", "421211", "212141",
    "214121", "412121", "111143", "111341", "131141", "114113", "114311", "411113", "411311", "113141",
    "114131", "311141", "411131", "211412", "211214", "211232", "2331112",
]
START_B = 104
STOP = 106


def encode(text):
    """Bar/space widths for ``text`` (raises ValueError outside ASCII 32..127)."""
    values = [START_B]
    for ch in text:
        code = ord(ch)
        if code < 32 or code > 127:
            raise ValueError(f"Code 128 B cannot encode {ch!r}")
        values.append(code - 32)
    check = (values[0] + sum(i * v for i, v in enumerate(values[1:], start=1))) % 103
    values += [check, STOP]
    widths = []
    for v in values:
        widths += [int(c) for c in PATTERNS[v]]
    return widths


def modules(text):
    """Total width in modules (without quiet zones)."""
    return sum(encode(text))
