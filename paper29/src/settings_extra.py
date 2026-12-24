"""Extra block H (22 Dec 2026; added after the main results).
Random start x timer variation for three poor styles. Layouts 501-530."""
WIN = [0, 10, 30, 60, 120]      # random start, minutes
VAR = [1, 10, 60]               # timer variation, seconds (uniform 0-T added to every retry gap)
ST = {
 'burst':    lambda T: dict(bo='credit', dr='sf12', gapc=1, gapr=T),
 'fix600up': lambda T: dict(bo='fix', fgap=600, fdbl=0, dr='up', jit2=T),
 'quickdbl': lambda T: dict(bo='nwave', dr='nw', gapc=1, gapr=T, jit2=T),
}
S = [dict(block='H', name=f'{s}|{r}|{n}|{w}|{T}',
          args=dict(g=4, R=8000, pol='tts', H=24, goff=0, curve=1, region=r, n=n, spread=60*w, **o(T)))
     for s, o in ST.items() for r in ('EU', 'IN') for n in (1000, 3000) for w in WIN for T in VAR]
SEEDS = range(501, 531)
if __name__ == '__main__':
    print(len(S), len(S)*len(SEEDS))
