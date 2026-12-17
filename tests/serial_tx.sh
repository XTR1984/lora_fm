sox 12345.wav -t raw -b8 -e unsigned-integer -c 1 -r 8000 - |  python3 ../python/lorafm.py --port /dev/ttyACM0  --tx  --freq 431500000 --txpower 2 --fcorr 10000 --rate 8000


