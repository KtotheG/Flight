"""Steady-state bulk enclosure air estimate, with a stack-driven rear vent pair."""
from math import pi, sqrt

GRAVITY = 9.81
RHO = 1.15           # kg/m³, conservative warm air
CP = 1005            # J/(kg K)
# Revision B slots are capsules. Subtract the missing square corners.
OUTER = 4 * (42 * 4 - (4 - pi) * 2**2)
INNER = 4 * (32 * 5 - (4 - pi) * 2.5**2)
SEPARATION = (110 * OUTER + 90 * INNER) / (OUTER + INNER) / 1000
BANK_AREA = (OUTER + INNER) / 1e6
DISCHARGE = 0.48     # both banks and path losses
WALL_UA = 0.18       # W/K, combined effective enclosure heat loss


def equilibrium(watts, ambient, open_fraction):
    equivalent_area = BANK_AREA * open_fraction / sqrt(2)
    low, high = 0.0, watts / WALL_UA
    for _ in range(60):
        rise = (low + high) / 2
        flow = DISCHARGE * equivalent_area * sqrt(
            2 * GRAVITY * SEPARATION * rise / (273.15 + ambient + rise / 2)
        )
        if (WALL_UA + RHO * CP * flow) * rise < watts:
            low = rise
        else:
            high = rise
    return ambient + (low + high) / 2


if __name__ == "__main__":
    print("Ambient °C,Power W,Open vents °C,Half-open °C,Blocked °C")
    for ambient in (25, 30, 35, 40):
        for watts in (2, 4, 6, 8):
            cases = [equilibrium(watts, ambient, f) for f in (1.0, 0.5, 0.0)]
            assert ambient < cases[0] <= cases[1] <= cases[2]
            print(f"{ambient},{watts}," + ",".join(f"{v:.2f}" for v in cases))
