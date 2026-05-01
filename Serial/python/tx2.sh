sox count.wav -t raw -b8 -e signed-integer -c 1 -r 8000 - |  python3 lorafm.py --port /dev/ttyACM0 --tx  --freq 431500000 --txpower 2 --fcorr 10000
