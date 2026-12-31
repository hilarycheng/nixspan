# Windows console ports for fixed /bin bindings.
mkdir -p "$out/ports"
python.exe -B tools/console-ports.py
MSYS2_ARG_CONV_EXCL="*" wsl.exe -e bash ports/downloads/build.sh
env -u MSYS2_ARG_CONV_EXCL bash ports/htop/3.5.3/build.sh
source tools/network-clients.sh
network_clients "$out/ports"
source ports/info-zip/3.0/build.sh
source ports/less/668/build.sh
