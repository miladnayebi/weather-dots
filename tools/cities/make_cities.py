#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generate components/app_cities/cities_data.c, the city picker's list.

The list is Dotted Clock's time-zone picker (west to east). Coordinates come
from the Open-Meteo geocoding API, taking the first result in the city's own
time zone, and are cached in cities.json so the C table regenerates offline.

Usage:
    python3 make_cities.py --fetch          # refresh cities.json from the API
    python3 make_cities.py ../../components/app_cities/cities_data.c
"""

import json
import os
import sys
import time
import urllib.parse
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
CACHE = os.path.join(HERE, "cities.json")
API = "https://geocoding-api.open-meteo.com/v1/search"
NAME_MAX = 12               # must match APP_CITIES_NAME_MAX

# (display name, IANA zone the result must be in)
CITIES = [
    ("Pago Pago", "Pacific/Pago_Pago"),
    ("Honolulu", "Pacific/Honolulu"),
    ("Marquesas", "Pacific/Marquesas"),
    ("Anchorage", "America/Anchorage"),
    ("Los Angeles", "America/Los_Angeles"),
    ("Tijuana", "America/Tijuana"),
    ("Denver", "America/Denver"),
    ("Phoenix", "America/Phoenix"),
    ("Vancouver", "America/Vancouver"),
    ("Calgary", "America/Edmonton"),
    ("Chicago", "America/Chicago"),
    ("Costa Rica", "America/Costa_Rica"),
    ("Guatemala", "America/Guatemala"),
    ("Mexico City", "America/Mexico_City"),
    ("Bogota", "America/Bogota"),
    ("Lima", "America/Lima"),
    ("Miami", "America/New_York"),
    ("New York", "America/New_York"),
    ("Panama", "America/Panama"),
    ("Quito", "America/Guayaquil"),
    ("Toronto", "America/Toronto"),
    ("Winnipeg", "America/Winnipeg"),
    ("Caracas", "America/Caracas"),
    ("Halifax", "America/Halifax"),
    ("Havana", "America/Havana"),
    ("La Paz", "America/La_Paz"),
    ("Manaus", "America/Manaus"),
    ("Puerto Rico", "America/Puerto_Rico"),
    ("Santiago", "America/Santiago"),
    ("St Johns", "America/St_Johns"),
    ("Asuncion", "America/Asuncion"),
    ("Buenos Aires", "America/Argentina/Buenos_Aires"),
    ("Montevideo", "America/Montevideo"),
    ("Sao Paulo", "America/Sao_Paulo"),
    ("Noronha", "America/Noronha"),
    ("Nuuk", "America/Nuuk"),
    ("Azores", "Atlantic/Azores"),
    ("Cape Verde", "Atlantic/Cape_Verde"),
    ("Accra", "Africa/Accra"),
    ("Canary", "Atlantic/Canary"),
    ("Casablanca", "Africa/Casablanca"),
    ("Dakar", "Africa/Dakar"),
    ("Lisbon", "Europe/Lisbon"),
    ("London", "Europe/London"),
    ("Reykjavik", "Atlantic/Reykjavik"),
    ("UTC", "Etc/UTC"),
    ("Algiers", "Africa/Algiers"),
    ("Amsterdam", "Europe/Amsterdam"),
    ("Belgrade", "Europe/Belgrade"),
    ("Berlin", "Europe/Berlin"),
    ("Brussels", "Europe/Brussels"),
    ("Budapest", "Europe/Budapest"),
    ("Copenhagen", "Europe/Copenhagen"),
    ("Dublin", "Europe/Dublin"),
    ("Kinshasa", "Africa/Kinshasa"),
    ("Lagos", "Africa/Lagos"),
    ("Madrid", "Europe/Madrid"),
    ("Oslo", "Europe/Oslo"),
    ("Paris", "Europe/Paris"),
    ("Prague", "Europe/Prague"),
    ("Rome", "Europe/Rome"),
    ("Stockholm", "Europe/Stockholm"),
    ("Tunis", "Africa/Tunis"),
    ("Vienna", "Europe/Vienna"),
    ("Warsaw", "Europe/Warsaw"),
    ("Zagreb", "Europe/Zagreb"),
    ("Zurich", "Europe/Zurich"),
    ("Athens", "Europe/Athens"),
    ("Beirut", "Asia/Beirut"),
    ("Bucharest", "Europe/Bucharest"),
    ("Cairo", "Africa/Cairo"),
    ("Chisinau", "Europe/Chisinau"),
    ("Helsinki", "Europe/Helsinki"),
    ("Jerusalem", "Asia/Jerusalem"),
    ("Johannesburg", "Africa/Johannesburg"),
    ("Kaliningrad", "Europe/Kaliningrad"),
    ("Kyiv", "Europe/Kyiv"),
    ("Maputo", "Africa/Maputo"),
    ("Nicosia", "Asia/Nicosia"),
    ("Riga", "Europe/Riga"),
    ("Sofia", "Europe/Sofia"),
    ("Tallinn", "Europe/Tallinn"),
    ("Vilnius", "Europe/Vilnius"),
    ("Addis Ababa", "Africa/Addis_Ababa"),
    ("Amman", "Asia/Amman"),
    ("Baghdad", "Asia/Baghdad"),
    ("Doha", "Asia/Qatar"),
    ("Istanbul", "Europe/Istanbul"),
    ("Kuwait", "Asia/Kuwait"),
    ("Minsk", "Europe/Minsk"),
    ("Moscow", "Europe/Moscow"),
    ("Nairobi", "Africa/Nairobi"),
    ("Riyadh", "Asia/Riyadh"),
    ("Tehran", "Asia/Tehran"),
    ("Baku", "Asia/Baku"),
    ("Dubai", "Asia/Dubai"),
    ("Mauritius", "Indian/Mauritius"),
    ("Tbilisi", "Asia/Tbilisi"),
    ("Yerevan", "Asia/Yerevan"),
    ("Kabul", "Asia/Kabul"),
    ("Almaty", "Asia/Almaty"),
    ("Karachi", "Asia/Karachi"),
    ("Maldives", "Indian/Maldives"),
    ("Tashkent", "Asia/Tashkent"),
    ("Colombo", "Asia/Colombo"),
    ("Mumbai", "Asia/Kolkata"),
    ("New Delhi", "Asia/Kolkata"),
    ("Kathmandu", "Asia/Kathmandu"),
    ("Bishkek", "Asia/Bishkek"),
    ("Dhaka", "Asia/Dhaka"),
    ("Yangon", "Asia/Yangon"),
    ("Bangkok", "Asia/Bangkok"),
    ("Ho Chi Minh", "Asia/Ho_Chi_Minh"),
    ("Jakarta", "Asia/Jakarta"),
    ("Novosibirsk", "Asia/Novosibirsk"),
    ("Beijing", "Asia/Shanghai"),
    ("Hong Kong", "Asia/Hong_Kong"),
    ("Kuala Lumpur", "Asia/Kuala_Lumpur"),
    ("Manila", "Asia/Manila"),
    ("Perth", "Australia/Perth"),
    ("Singapore", "Asia/Singapore"),
    ("Taipei", "Asia/Taipei"),
    ("Ulaanbaatar", "Asia/Ulaanbaatar"),
    ("Pyongyang", "Asia/Pyongyang"),
    ("Seoul", "Asia/Seoul"),
    ("Tokyo", "Asia/Tokyo"),
    ("Adelaide", "Australia/Adelaide"),
    ("Darwin", "Australia/Darwin"),
    ("Brisbane", "Australia/Brisbane"),
    ("Guam", "Pacific/Guam"),
    ("Hobart", "Australia/Hobart"),
    ("Melbourne", "Australia/Melbourne"),
    ("Sydney", "Australia/Sydney"),
    ("Vladivostok", "Asia/Vladivostok"),
    ("Lord Howe", "Australia/Lord_Howe"),
    ("Magadan", "Asia/Magadan"),
    ("Noumea", "Pacific/Noumea"),
    ("Auckland", "Pacific/Auckland"),
    ("Fiji", "Pacific/Fiji"),
    ("Kamchatka", "Asia/Kamchatka"),
    ("Chatham", "Pacific/Chatham"),
    ("Apia", "Pacific/Apia"),
    ("Tonga", "Pacific/Tongatapu"),
    ("Kiritimati", "Pacific/Kiritimati"),
]

# Names the API resolves to something else first, or that are not places.
QUERY = {
    "Marquesas": "Atuona",
    "Costa Rica": "San Jose",
    "Guatemala": "Guatemala City",
    "Panama": "Panama City",
    "Kuwait": "Kuwait City",
    "Hong Kong": "Hong Kong",
    "Singapore": "Singapore",
    "St Johns": "St. John's",
    "Noronha": "Fernando de Noronha Airport",
    "Cape Verde": "Praia",
    "Kamchatka": "Petropavlovsk-Kamchatsky",
    "Chatham": "Waitangi",
    "Kiritimati": "Tabwakea",
}
# Time-zone entries that are not places.
SKIP = {"UTC"}


def geocode(name, zone):
    query = urllib.parse.urlencode({"name": QUERY.get(name, name), "count": 20,
                                    "language": "en", "format": "json"})
    with urllib.request.urlopen(f"{API}?{query}", timeout=20) as reply:
        results = json.load(reply).get("results", [])
    for r in results:
        if r.get("timezone") == zone:
            return r
    return None


def fetch():
    out, missing = [], []
    for name, zone in CITIES:
        if name in SKIP:
            continue
        r = geocode(name, zone)
        if not r:
            missing.append(f"{name} ({zone})")
            continue
        out.append({"name": name, "zone": zone, "country": r.get("country_code", ""),
                    "lat": round(r["latitude"], 2), "lon": round(r["longitude"], 2)})
        time.sleep(0.2)
    if missing:
        sys.exit("no result in the expected zone for: " + ", ".join(missing))
    with open(CACHE, "w", encoding="utf-8") as fh:
        json.dump(out, fh, indent=1)
        fh.write("\n")


def generate(output):
    with open(CACHE, encoding="utf-8") as fh:
        cities = json.load(fh)
    lines = [
        "// SPDX-License-Identifier: Apache-2.0",
        "// Generated by tools/cities/make_cities.py from cities.json. Do not edit.",
        '#include "app_cities_data.h"',
        "",
        "const app_cities_city_t APP_CITIES[] = {",
    ]
    for c in cities:
        assert len(c["name"]) <= NAME_MAX and c["name"].isascii(), c["name"]
        lines.append(f'    {{ "{c["name"]}", "{c["country"]}", {c["lat"]:.2f}f, {c["lon"]:.2f}f }},')
    lines += ["};", "", "const unsigned APP_CITIES_COUNT = sizeof(APP_CITIES) / sizeof(APP_CITIES[0]);", ""]
    with open(output, "w", encoding="utf-8") as fh:
        fh.write("\n".join(lines))


if __name__ == "__main__":
    if sys.argv[1:] == ["--fetch"]:
        fetch()
    elif len(sys.argv) == 2:
        generate(sys.argv[1])
    else:
        sys.exit(__doc__)
