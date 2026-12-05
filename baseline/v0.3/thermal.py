import math
def temp(w,t,area=.00128,ua=.15,cd=.6,h=.1):
    lo,hi=0,200
    for _ in range(80):
        d=(lo+hi)/2
        q=cd*area/math.sqrt(2)*math.sqrt(2*9.81*h*d/(273.15+t+d))
        if ua*d+1.15*1005*q*d<w:lo=d
        else:hi=d
    return t+(lo+hi)/2
for t in (25,30,35,40):
    for w in (2,4,6,8):
        print(f'{t},{w},{temp(w,t):.2f},{temp(w,t,area=.00064):.2f},{temp(w,t,area=0):.2f}')
assert temp(8,40)>temp(4,40)
assert temp(8,40,area=.00064)>temp(8,40)
