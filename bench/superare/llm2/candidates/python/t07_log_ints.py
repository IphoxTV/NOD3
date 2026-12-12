import re
xs = [int(x) for x in re.findall(r"-?\d+", "err 12 ok -3 retry 40 done")]
print(len(xs), sum(xs))
