// Runtime profile captions independently observed in VEConfigure for firmware 2623563.
// Country codes are stored values; their menu order is not their numeric order.
export const GRID_LABELS_2623563 = {
  "0": "None: (feeding energy from DC to grid not allowed)",
  "1": "Other: not compliant to any grid code standard",
  "21": "Other: AC Neutral path externally joined (not compliant)",
  "22": "Australia A: AS/NZS 4777.2:2020+A1+A2 stand alone app. M (no N-bypass)",
  "23": "Australia B: AS/NZS 4777.2:2020+A1+A2 stand alone app. M (no N-bypass)",
  "24": "Australia C: AS/NZS 4777.2:2020+A1+A2 stand alone app. M (no N-bypass)",
  "26": "Australia A: AS/NZS 4777.2:2020+A1+A2 stand alone app. M (with N-bypass)",
  "27": "Australia B: AS/NZS 4777.2:2020+A1+A2 stand alone app. M (with N-bypass)",
  "28": "Australia C: AS/NZS 4777.2:2020+A1+A2 stand alone app. M (with N-bypass)",
  "6": "Australia: AS/NZS 4777.2:2015 (AC Neutral path not externally joined)",
  "16": "Australia: AS/NZS 4777.2:2015 (AC Neutral Path externally joined)",
  "12": "Austria: TOR-Erzeuger A V1.1:2019-12",
  "11": "Belgium: C10/11 ed. 2.1:2019-09",
  "13": "Chile: NTG-BT 2014",
  "30": "Czech: Czech 2024 PPDS type A1/A2",
  "18": "Denmark: DK1, Western Denmark (Technical regulation 3.3.1)",
  "19": "Denmark: DK2, Eastern Denmark (Technical regulation 3.3.1)",
  "17": "Europe: EN50549-1:2019",
  "9": "France: VDE V 0126-1-1 VFR 2019",
  "5": "Germany: VDE-AR-N 4105:2018-11, internal NS protection",
  "4": "Germany: VDE-AR-N 4105:2018-11, external NS protection",
  "3": "Italy: CEI 0-21, 2014-09 and CEI 0-21;V1, 2014-12",
  "25": "New Zealand: AS/NZS 4777.2:2020+A1+A2 stand alone app. M (no N-bypass)",
  "29": "New Zealand: AS/NZS 4777.2:2020+A1+A2 stand alone app. M (with N-bypass)",
  "7": "New Zealand: AS/NZS 4777.2:2015 (AC Neutral path not externally joined)",
  "15": "New Zealand: AS/NZS 4777.2:2015 (AC Neutral Path externally joined)",
  "20": "Northern Ireland: G99/NI April 2019",
  "32": "Poland Commission Regulation (EU) 2016/631; Wymogi ogólnego stosowania 18-12-2018; zasady wykorzysta certyfikatow v.1.2 (26/04/2021)",
  "14": "Romania: TOR-D4 derivative",
  "8": "South Africa: NRS 097-2-1:2017",
  "10": "Spain: RD 1699/2011 | UNE 206007-1:2013IN",
  "2": "UK: G99/1 Amendment 8",
  "31": "UK: G98/1 Amendment 6 (16A max.)"
};

// Menu families observed in VEConfigure's grid selector for the supported files.
const thirty = new Set([2615498,2623498,2627508,2699502,2699508]);
const thirtyThree = new Set([2601560,2611552,2623552,2623556,2623558,2623563,2623570,
  2629551,2629552,2629556,2629558,2699552,2699562]);

export const LEGACY_GRID_LABELS_2628459 = {
  "0": "None: (feeding energy from DC to grid not allowed)",
  "1": "Other: not compliant to any grid code standard",
  "2": "UK: G83/2 August 2012, G59/3-1 August 2014",
  "3": "Italy: CEI 0-21, 2014-09 and CEI 0-21;V1, 2014-12",
  "4": "Germany: VDE-AR-N 4105:2011-08, external NS protection",
  "5": "Germany: VDE-AR-N 4105:2011-08, internal NS protection",
  "6": "Australia: AS/NZS 4777.2:2015 (AC Neutral path not externally joined)",
  "7": "New Zealand: AS/NZS 4777.2:2015 (AC Neutral path not externally joined)",
  "8": "South Africa: NRS 097-2-1:2017",
  "9": "France: UTE C15-712-1:2013-07",
  "10": "Spain: RD 1699/2011 | UNE 206007-1:2013IN",
  "11": "Belgium: C10/11:2012-04",
  "12": "Austria: TOR-D4 V2.3:2016-7"
};

export function nativeGridLabel(firmware, count, code) {
  if (!Number.isInteger(code) || code < 0 || code >= count) return null;
  if (count === 30 && thirty.has(firmware)) {
    return code === 2 ? 'UK: G98/1 Amendment 6, G99/1 Amendment 8' : GRID_LABELS_2623563[code];
  }
  if (count === 33 && thirtyThree.has(firmware)) return GRID_LABELS_2623563[code];
  return null;
}
