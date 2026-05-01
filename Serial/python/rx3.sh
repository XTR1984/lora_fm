#python3 lorafm.py --rx --freq 432800000 --duration=80000 --output test.bin
python3 lorafm.py --rx --duration=50000 --rate=8000 --freq 450375000 --fcorr 10000 | sox -t raw -c1 -b8 -r 16000 -e unsigned-integer - rx.wav
