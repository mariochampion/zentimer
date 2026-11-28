# PlatformIO pre-script: copy root-level content files into data/ so
# `pio run -t uploadfs` puts them on the CYD's LittleFS partition.
import os
import shutil

Import("env")  # noqa: F821  (provided by PlatformIO/SCons)

project_dir = env.subst("$PROJECT_DIR")  # noqa: F821
data_dir = os.path.join(project_dir, "data")
os.makedirs(data_dir, exist_ok=True)

for name in ["break-quotes.txt"]:
    src = os.path.join(project_dir, name)
    if os.path.isfile(src):
        shutil.copy2(src, os.path.join(data_dir, name))
