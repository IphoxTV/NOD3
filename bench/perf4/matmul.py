import sys
n = int(sys.argv[1]); a = []; b = []; i = 0
while i < n:
    ra = []; rb = []; j = 0
    while j < n:
        ra.append((i*3+j*5)%7); rb.append((i*7+j*2)%5); j = j+1
    a.append(ra); b.append(rb); i = i+1
checksum = 0; i = 0
while i < n:
    j = 0
    while j < n:
        s = 0; k = 0
        while k < n:
            s = s + a[i][k]*b[k][j]; k = k+1
        checksum = checksum + s; j = j+1
    i = i+1
print(checksum)
