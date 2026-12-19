#include "flight_data.h"

#include <assert.h>
#include <stdio.h>

int main(void)
{
    char output[5] = {0};
    assert(!flight_icao_parse("", output));
    assert(!flight_icao_parse("K", output));
    assert(!flight_icao_parse("KJ", output));
    assert(!flight_icao_parse("KJF", output));
    assert(!flight_icao_parse("KJFK?", output));
    assert(!flight_icao_parse(NULL, output));
    assert(!flight_icao_parse("KJFK", NULL));
    assert(flight_icao_parse("kjfk", output));
    assert(output[0] == 'K' && output[1] == 'J' &&
           output[2] == 'F' && output[3] == 'K' && output[4] == '\0');
    puts("ICAO parser short-input bounds checks passed");
    return 0;
}
