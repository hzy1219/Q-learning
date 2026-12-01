import io
import sys

path = sys.argv[1]
with io.open(path, "r", encoding="utf-8", newline="") as f:
    lines = f.read().split("\n")

odd = []
for i, line in enumerate(lines):
    n = line.count('"')
    if n == 0:
        continue
    if n % 2 != 0:
        odd.append((i + 1, line))
        continue
    out = []
    open_next = True
    for ch in line:
        if ch == '"':
            out.append("\u201c" if open_next else "\u201d")
            open_next = not open_next
        else:
            out.append(ch)
    lines[i] = "".join(out)

if odd:
    for ln, text in odd:
        print("ODD line %d: %s" % (ln, text))
    sys.exit(1)

with io.open(path, "w", encoding="utf-8", newline="") as f:
    f.write("\n".join(lines))
print("replaced pairs in %s" % path)
