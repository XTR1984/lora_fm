sox 12345.wav -t raw -b8 -e unsigned-integer -c 1 -r 16000 - |  python3 ../python/lorafm.py --host 192.168.168.111 --tx  --freq 431500000 --txpower 2 --fcorr 10000 --rate 16000
#sox count.wav -t raw -b8 -e signed-integer -c 1 -r 8000 - |  python3 ../python/lorafm.py --host 192.168.168.111 --tx  --freq 431500000 --txpower 2 --fcorr 10000

