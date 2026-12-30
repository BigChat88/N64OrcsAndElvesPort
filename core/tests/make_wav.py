#!/usr/bin/env python3
"""Write a 2 second 8 kHz test tone."""
import math
import struct
import sys
import wave

with wave.open(sys.argv[1], "wb") as w:
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(8000)
    w.writeframes(b"".join(struct.pack("<h", int(9000 * math.sin(i * 0.345))) for i in range(16000)))
