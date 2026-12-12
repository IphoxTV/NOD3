import re
nums=[int(x) for x in re.findall(r'[0-9]+','a12 b3 c456 d')]
print(len(nums),sum(nums))
