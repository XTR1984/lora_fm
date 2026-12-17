#python3 lorafm.py --rx --freq 432800000 --duration=80000 --output test.bin
python3 ../python/lorafm.py --rx --host 192.168.168.111 --duration=0 --rate=8000 --freq 431500000 | aplay --rate=8000 --channel=1 --format=u8

