m = [[1,2,3],[4,5,6],[7,8,10]]
print(" ".join(str(sum(r)) for r in m), sum(m[i][i] for i in range(3)))
