/*******************************************************
 * Volume table for control volume fonction
 *
 * Valeur 12 bits envoyée au DAC AD7545 pour chaque pas de volume
 * (0..VOL_MAX_INDEX). Stockée en Flash (PROGMEM) : l'ancienne table
 * 81 x 12 octets occupait 972 octets de RAM.
 * Le bit i de la valeur est envoyé sur buspins[i].
 *******************************************************/

const uint16_t ADVol[VOL_MAX_INDEX + 1] PROGMEM = {
     0,   20,   41,   61,   82,  103,  123,  145,  164,  186,  //  0- 9
   205,  227,  246,  268,  287,  309,  328,  349,  369,  390,  // 10-19
   410,  451,  491,  532,  573,  614,  655,  696,  737,  778,  // 20-29
   819,  860,  901,  942,  983, 1024, 1065, 1106, 1147, 1188,  // 30-39
  1229, 1270, 1310, 1351, 1392, 1433, 1474, 1515, 1556, 1597,  // 40-49
  1638, 1720, 1802, 1884, 1966, 2048, 2129, 2211, 2293, 2375,  // 50-59
  2457, 2539, 2621, 2703, 2785, 2867, 2948, 3030, 3112, 3194,  // 60-69
  3276, 3358, 3440, 3522, 3604, 3686, 3767, 3849, 3931, 4013,  // 70-79
  4095                                                         // 80
};

// Valeur DAC d'un pas de volume (borné à la table)
uint16_t volumeToDac(int16_t idx)
{
  if (idx < 0) idx = 0;
  if (idx > VOL_MAX_INDEX) idx = VOL_MAX_INDEX;
  return pgm_read_word(&ADVol[idx]);
}

/*******************************************************
 * End of File
 *******************************************************/
