#python3 lorafm.py --rx --freq 432800000 --duration=80000 --output test.bin
python3 ../python/lorafm.py --rx --port /dev/ttyACM0 --duration=0 --rate=8000 --freq 432800000 | aplay  --channel=1 --format=u8
