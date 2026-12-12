import configparser, io
cfg = configparser.ConfigParser()
cfg.read_string("[db]\nhost=localhost\nport=5432\n[ui]\ntheme=dark\n")
for k, v in cfg["db"].items(): print(f"{k}={v}")
print(cfg["ui"]["theme"])
