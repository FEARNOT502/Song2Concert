"""The web's fan-light cues closed round a centre stage (shared by the shows' stick materials)."""


# Round a centre stage the seat's place round the house (aPlace.x, 0..1) comes back to 0 where it started, but
# three of the web's sweeps run it a fraction of their colour cycle (two slanted gradients, the tide's two-colour
# blend, the bridge's pulse running across), so at that line (the stadium's short side, mid way) the colour jumps.
# Round, each takes a whole number of its cycles and the pulse runs round; an end stage keeps the web's.
ROUND_CLOSE = (
    ("float span(float n, float per)",
     "float ring(float k, float n) { return uRound > 0.5 ? aPlace.x * 4.0 * max(1.0, floor(n / 4.0 + 0.5)) + k * n * aPlace.y"
     " : slant(k) * n; }\n      float ringDuo(float n) { return uRound > 0.5 ? aPlace.x * max(1.0, floor(n + 0.5)) : aPlace.x * n; }\n"
     "      float span(float n, float per)"),
    ("grad(c0 + slant(0.5) * 2.0)", "grad(c0 + ring(0.5, 2.0))"),
    ("grad(c0 + slant(0.8) * 3.0 - ph * 0.5)", "grad(c0 + ring(0.8, 3.0) - ph * 0.5)"),
    ("duo(az() * 0.5 - bar / 8.0, c0, c0 + 1.0)", "duo(ringDuo(0.5) - bar / 8.0, c0, c0 + 1.0)"),
    ("float x = frac(ph) * 1.4 - 0.2 - az();",
     "float x = uRound > 0.5 ? frac(frac(ph) - az() + 0.5) - 0.5 : frac(ph) * 1.4 - 0.2 - az();"),
)


def close_round(cues):
    for old, new in ROUND_CLOSE:
        if cues.count(old) != 1:
            raise RuntimeError("fan cues changed: " + old)
        cues = cues.replace(old, new)
    return cues
