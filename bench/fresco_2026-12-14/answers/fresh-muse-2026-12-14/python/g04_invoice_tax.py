import sys

def main():
    totals = {}
    total_net = 0
    total_tax = 0
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        item, qty_s, unit_s, tax_bp_s = line.split(",")
        qty = int(qty_s)
        unit_cents = int(unit_s)
        tax_bp = int(tax_bp_s)
        net = qty * unit_cents
        tax = (net * tax_bp + 5000) // 10000
        if tax_bp in totals:
            n, t = totals[tax_bp]
            totals[tax_bp] = (n + net, t + tax)
        else:
            totals[tax_bp] = (net, tax)
        total_net += net
        total_tax += tax
    for tax_bp in sorted(totals):
        net, tax = totals[tax_bp]
        print(f"{tax_bp} {net} {tax} {net + tax}")
    print(f"TOTAL {total_net} {total_tax} {total_net + total_tax}")

if __name__ == "__main__":
    main()
