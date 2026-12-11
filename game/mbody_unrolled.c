/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Written by tools/gen_mbody_unrolled.py: do not edit by hand; change the script and run it again.

   The multibody solver (mbody.c) written out, operation by operation, for the patterns of rows the installed cars
   share, as the game has three such solvers (spec_multicorps 5.4). For each pattern N:
   - patternN_pairs: the assembly pairs mb_build makes for it; a system whose pairs are exactly these, in this order,
     takes the pattern's code (mb_unrolled_find);
   - patternN_assemble: A = J M^-1 J^T, the generic assembly's sums pair by pair (mbody.c, assemble_by_pairs);
   - patternN_factor_and_solve: A = L D L^T and the substitutions, the generic programs' operations one by one
     (mbody.c, factor_and_solve_by_programs).
   Every value is computed by the same chain of operations, in the same order, as the generic solver: the results are
   the same to the bit. Written out, without indices to read or loops to run, the compiler can interleave the
   independent chains, which the console's in-order floating-point unit needs (physics.c keeps the fastest form). */
#include <string.h>

#include "mbody_internal.h"

/* The product of slot i's J with slot k's M^-1 J (six values each: the linear part, then the angular part), the two
   parts summed apart and then together, as the generic assembly sums them. */
MB_INLINE mbreal pair_product(const MbSys *s, int i, int k) {
    const mbreal *x = s->j[i], *z = s->k[k];
    return (x[0] * z[0] + x[1] * z[1] + x[2] * z[2]) + (x[3] * z[3] + x[4] * z[4] + x[5] * z[5]);
}

/* The same when one of the two rows is a hinge's, which has no linear part: the angular part alone. */
MB_INLINE mbreal pair_product_angular(const MbSys *s, int i, int k) {
    const mbreal *x = s->j[i], *z = s->k[k];
    return x[3] * z[3] + x[4] * z[4] + x[5] * z[5];
}

/* Pattern 0, first met with FBMW07/SAUBER/NH07.veh: 40 rows, 330 entries of L below the diagonal, 378 + 112
   assembly pairs. Independent suspensions: 0 the car's body; 1, 2, 5, 6 the front-left, front-right, rear-left and
   rear-right wheel carriers, each held to the body by five bars; 3, 4, 7, 8 their wheels, each on its carrier by a
   ball joint and a hinge. */
static const unsigned short pattern0_pairs[490][3] = {
    {40, 40, 20}, {42, 40, 90}, {42, 42, 21}, {44, 40, 96}, {44, 42, 97}, {44, 44, 22}, {46, 40, 103}, {46, 42, 104},
    {46, 44, 105}, {46, 46, 23}, {48, 40, 111}, {48, 42, 112}, {48, 44, 113}, {48, 46, 114}, {48, 48, 24},
    {50, 40, 120}, {50, 42, 121}, {50, 44, 122}, {50, 46, 123}, {50, 48, 124}, {50, 50, 25}, {52, 40, 130},
    {52, 42, 131}, {52, 44, 132}, {52, 46, 133}, {52, 48, 134}, {52, 50, 135}, {52, 52, 26}, {54, 40, 141},
    {54, 42, 142}, {54, 44, 143}, {54, 46, 144}, {54, 48, 145}, {54, 50, 146}, {54, 52, 147}, {54, 54, 27},
    {56, 40, 153}, {56, 42, 154}, {56, 44, 155}, {56, 46, 156}, {56, 48, 157}, {56, 50, 158}, {56, 52, 159},
    {56, 54, 160}, {56, 56, 28}, {58, 40, 166}, {58, 42, 167}, {58, 44, 168}, {58, 46, 169}, {58, 48, 170},
    {58, 50, 171}, {58, 52, 172}, {58, 54, 173}, {58, 56, 174}, {58, 58, 29}, {60, 40, 180}, {60, 42, 181},
    {60, 44, 182}, {60, 46, 183}, {60, 48, 184}, {60, 50, 185}, {60, 52, 186}, {60, 54, 187}, {60, 56, 188},
    {60, 58, 189}, {60, 60, 30}, {62, 40, 195}, {62, 42, 196}, {62, 44, 197}, {62, 46, 198}, {62, 48, 199},
    {62, 50, 200}, {62, 52, 201}, {62, 54, 202}, {62, 56, 203}, {62, 58, 204}, {62, 60, 205}, {62, 62, 31},
    {64, 40, 211}, {64, 42, 212}, {64, 44, 213}, {64, 46, 214}, {64, 48, 215}, {64, 50, 216}, {64, 52, 217},
    {64, 54, 218}, {64, 56, 219}, {64, 58, 220}, {64, 60, 221}, {64, 62, 222}, {64, 64, 32}, {66, 40, 228},
    {66, 42, 229}, {66, 44, 230}, {66, 46, 231}, {66, 48, 232}, {66, 50, 233}, {66, 52, 234}, {66, 54, 235},
    {66, 56, 236}, {66, 58, 237}, {66, 60, 238}, {66, 62, 239}, {66, 64, 240}, {66, 66, 33}, {68, 40, 246},
    {68, 42, 247}, {68, 44, 248}, {68, 46, 249}, {68, 48, 250}, {68, 50, 251}, {68, 52, 252}, {68, 54, 253},
    {68, 56, 254}, {68, 58, 255}, {68, 60, 256}, {68, 62, 257}, {68, 64, 258}, {68, 66, 259}, {68, 68, 34},
    {70, 40, 265}, {70, 42, 266}, {70, 44, 267}, {70, 46, 268}, {70, 48, 269}, {70, 50, 270}, {70, 52, 271},
    {70, 54, 272}, {70, 56, 273}, {70, 58, 274}, {70, 60, 275}, {70, 62, 276}, {70, 64, 277}, {70, 66, 278},
    {70, 68, 279}, {70, 70, 35}, {72, 40, 285}, {72, 42, 286}, {72, 44, 287}, {72, 46, 288}, {72, 48, 289},
    {72, 50, 290}, {72, 52, 291}, {72, 54, 292}, {72, 56, 293}, {72, 58, 294}, {72, 60, 295}, {72, 62, 296},
    {72, 64, 297}, {72, 66, 298}, {72, 68, 299}, {72, 70, 300}, {72, 72, 36}, {74, 40, 306}, {74, 42, 307},
    {74, 44, 308}, {74, 46, 309}, {74, 48, 310}, {74, 50, 311}, {74, 52, 312}, {74, 54, 313}, {74, 56, 314},
    {74, 58, 315}, {74, 60, 316}, {74, 62, 317}, {74, 64, 318}, {74, 66, 319}, {74, 68, 320}, {74, 70, 321},
    {74, 72, 322}, {74, 74, 37}, {76, 40, 328}, {76, 42, 329}, {76, 44, 330}, {76, 46, 331}, {76, 48, 332},
    {76, 50, 333}, {76, 52, 334}, {76, 54, 335}, {76, 56, 336}, {76, 58, 337}, {76, 60, 338}, {76, 62, 339},
    {76, 64, 340}, {76, 66, 341}, {76, 68, 342}, {76, 70, 343}, {76, 72, 344}, {76, 74, 345}, {76, 76, 38},
    {78, 40, 351}, {78, 42, 352}, {78, 44, 353}, {78, 46, 354}, {78, 48, 355}, {78, 50, 356}, {78, 52, 357},
    {78, 54, 358}, {78, 56, 359}, {78, 58, 360}, {78, 60, 361}, {78, 62, 362}, {78, 64, 363}, {78, 66, 364},
    {78, 68, 365}, {78, 70, 366}, {78, 72, 367}, {78, 74, 368}, {78, 76, 369}, {78, 78, 39}, {1, 1, 0}, {3, 1, 40},
    {3, 3, 1}, {5, 1, 41}, {5, 3, 42}, {5, 5, 2}, {41, 1, 80}, {41, 3, 81}, {41, 5, 82}, {41, 41, 20}, {43, 1, 85},
    {43, 3, 86}, {43, 5, 87}, {43, 41, 90}, {43, 43, 21}, {45, 1, 91}, {45, 3, 92}, {45, 5, 93}, {45, 41, 96},
    {45, 43, 97}, {45, 45, 22}, {47, 1, 98}, {47, 3, 99}, {47, 5, 100}, {47, 41, 103}, {47, 43, 104}, {47, 45, 105},
    {47, 47, 23}, {49, 1, 106}, {49, 3, 107}, {49, 5, 108}, {49, 41, 111}, {49, 43, 112}, {49, 45, 113}, {49, 47, 114},
    {49, 49, 24}, {7, 7, 3}, {9, 7, 43}, {9, 9, 4}, {11, 7, 44}, {11, 9, 45}, {11, 11, 5}, {51, 7, 115}, {51, 9, 116},
    {51, 11, 117}, {51, 51, 25}, {53, 7, 125}, {53, 9, 126}, {53, 11, 127}, {53, 51, 135}, {53, 53, 26}, {55, 7, 136},
    {55, 9, 137}, {55, 11, 138}, {55, 51, 146}, {55, 53, 147}, {55, 55, 27}, {57, 7, 148}, {57, 9, 149}, {57, 11, 150},
    {57, 51, 158}, {57, 53, 159}, {57, 55, 160}, {57, 57, 28}, {59, 7, 161}, {59, 9, 162}, {59, 11, 163}, {59, 51, 171},
    {59, 53, 172}, {59, 55, 173}, {59, 57, 174}, {59, 59, 29}, {0, 0, 0}, {2, 0, 40}, {2, 2, 1}, {4, 0, 41}, {4, 2, 42},
    {4, 4, 2}, {6, 6, 3}, {8, 6, 43}, {8, 8, 4}, {10, 6, 44}, {10, 8, 45}, {10, 10, 5}, {21, 21, 10}, {23, 21, 60},
    {23, 23, 11}, {25, 21, 61}, {25, 23, 62}, {25, 25, 12}, {61, 21, 175}, {61, 23, 176}, {61, 25, 177}, {61, 61, 30},
    {63, 21, 190}, {63, 23, 191}, {63, 25, 192}, {63, 61, 205}, {63, 63, 31}, {65, 21, 206}, {65, 23, 207},
    {65, 25, 208}, {65, 61, 221}, {65, 63, 222}, {65, 65, 32}, {67, 21, 223}, {67, 23, 224}, {67, 25, 225},
    {67, 61, 238}, {67, 63, 239}, {67, 65, 240}, {67, 67, 33}, {69, 21, 241}, {69, 23, 242}, {69, 25, 243},
    {69, 61, 256}, {69, 63, 257}, {69, 65, 258}, {69, 67, 259}, {69, 69, 34}, {27, 27, 13}, {29, 27, 63}, {29, 29, 14},
    {31, 27, 64}, {31, 29, 65}, {31, 31, 15}, {71, 27, 260}, {71, 29, 261}, {71, 31, 262}, {71, 71, 35}, {73, 27, 280},
    {73, 29, 281}, {73, 31, 282}, {73, 71, 300}, {73, 73, 36}, {75, 27, 301}, {75, 29, 302}, {75, 31, 303},
    {75, 71, 321}, {75, 73, 322}, {75, 75, 37}, {77, 27, 323}, {77, 29, 324}, {77, 31, 325}, {77, 71, 343},
    {77, 73, 344}, {77, 75, 345}, {77, 77, 38}, {79, 27, 346}, {79, 29, 347}, {79, 31, 348}, {79, 71, 366},
    {79, 73, 367}, {79, 75, 368}, {79, 77, 369}, {79, 79, 39}, {20, 20, 10}, {22, 20, 60}, {22, 22, 11}, {24, 20, 61},
    {24, 22, 62}, {24, 24, 12}, {26, 26, 13}, {28, 26, 63}, {28, 28, 14}, {30, 26, 64}, {30, 28, 65}, {30, 30, 15},
    {13, 1, 46}, {13, 3, 47}, {13, 5, 48}, {13, 13, 6}, {15, 1, 49}, {15, 3, 50}, {15, 5, 51}, {15, 13, 52},
    {15, 15, 7}, {41, 13, 83}, {41, 15, 84}, {43, 13, 88}, {43, 15, 89}, {45, 13, 94}, {45, 15, 95}, {47, 13, 101},
    {47, 15, 102}, {49, 13, 109}, {49, 15, 110}, {17, 7, 53}, {17, 9, 54}, {17, 11, 55}, {17, 17, 8}, {19, 7, 56},
    {19, 9, 57}, {19, 11, 58}, {19, 17, 59}, {19, 19, 9}, {51, 17, 118}, {51, 19, 119}, {53, 17, 128}, {53, 19, 129},
    {55, 17, 139}, {55, 19, 140}, {57, 17, 151}, {57, 19, 152}, {59, 17, 164}, {59, 19, 165}, {12, 0, 46}, {12, 2, 47},
    {12, 4, 48}, {12, 12, 6}, {14, 0, 49}, {14, 2, 50}, {14, 4, 51}, {14, 12, 52}, {14, 14, 7}, {16, 6, 53},
    {16, 8, 54}, {16, 10, 55}, {16, 16, 8}, {18, 6, 56}, {18, 8, 57}, {18, 10, 58}, {18, 16, 59}, {18, 18, 9},
    {33, 21, 66}, {33, 23, 67}, {33, 25, 68}, {33, 33, 16}, {35, 21, 69}, {35, 23, 70}, {35, 25, 71}, {35, 33, 72},
    {35, 35, 17}, {61, 33, 178}, {61, 35, 179}, {63, 33, 193}, {63, 35, 194}, {65, 33, 209}, {65, 35, 210},
    {67, 33, 226}, {67, 35, 227}, {69, 33, 244}, {69, 35, 245}, {37, 27, 73}, {37, 29, 74}, {37, 31, 75}, {37, 37, 18},
    {39, 27, 76}, {39, 29, 77}, {39, 31, 78}, {39, 37, 79}, {39, 39, 19}, {71, 37, 263}, {71, 39, 264}, {73, 37, 283},
    {73, 39, 284}, {75, 37, 304}, {75, 39, 305}, {77, 37, 326}, {77, 39, 327}, {79, 37, 349}, {79, 39, 350},
    {32, 20, 66}, {32, 22, 67}, {32, 24, 68}, {32, 32, 16}, {34, 20, 69}, {34, 22, 70}, {34, 24, 71}, {34, 32, 72},
    {34, 34, 17}, {36, 26, 73}, {36, 28, 74}, {36, 30, 75}, {36, 36, 18}, {38, 26, 76}, {38, 28, 77}, {38, 30, 78},
    {38, 36, 79}, {38, 38, 19}
};

/* Pattern 0's A = J M^-1 J^T: a[0..40) the diagonal, a[40..370) the entries below it; each pair of slots on one
   body adds its product, in the pairs' order. */
static void pattern0_assemble(MbSys *s) {
    mbreal *a = s->a;
    memset(a, 0, sizeof(mbreal) * 370);
    /* body 0 */
    a[20] += pair_product(s, 40, 40);
    a[90] += pair_product(s, 42, 40);
    a[21] += pair_product(s, 42, 42);
    a[96] += pair_product(s, 44, 40);
    a[97] += pair_product(s, 44, 42);
    a[22] += pair_product(s, 44, 44);
    a[103] += pair_product(s, 46, 40);
    a[104] += pair_product(s, 46, 42);
    a[105] += pair_product(s, 46, 44);
    a[23] += pair_product(s, 46, 46);
    a[111] += pair_product(s, 48, 40);
    a[112] += pair_product(s, 48, 42);
    a[113] += pair_product(s, 48, 44);
    a[114] += pair_product(s, 48, 46);
    a[24] += pair_product(s, 48, 48);
    a[120] += pair_product(s, 50, 40);
    a[121] += pair_product(s, 50, 42);
    a[122] += pair_product(s, 50, 44);
    a[123] += pair_product(s, 50, 46);
    a[124] += pair_product(s, 50, 48);
    a[25] += pair_product(s, 50, 50);
    a[130] += pair_product(s, 52, 40);
    a[131] += pair_product(s, 52, 42);
    a[132] += pair_product(s, 52, 44);
    a[133] += pair_product(s, 52, 46);
    a[134] += pair_product(s, 52, 48);
    a[135] += pair_product(s, 52, 50);
    a[26] += pair_product(s, 52, 52);
    a[141] += pair_product(s, 54, 40);
    a[142] += pair_product(s, 54, 42);
    a[143] += pair_product(s, 54, 44);
    a[144] += pair_product(s, 54, 46);
    a[145] += pair_product(s, 54, 48);
    a[146] += pair_product(s, 54, 50);
    a[147] += pair_product(s, 54, 52);
    a[27] += pair_product(s, 54, 54);
    a[153] += pair_product(s, 56, 40);
    a[154] += pair_product(s, 56, 42);
    a[155] += pair_product(s, 56, 44);
    a[156] += pair_product(s, 56, 46);
    a[157] += pair_product(s, 56, 48);
    a[158] += pair_product(s, 56, 50);
    a[159] += pair_product(s, 56, 52);
    a[160] += pair_product(s, 56, 54);
    a[28] += pair_product(s, 56, 56);
    a[166] += pair_product(s, 58, 40);
    a[167] += pair_product(s, 58, 42);
    a[168] += pair_product(s, 58, 44);
    a[169] += pair_product(s, 58, 46);
    a[170] += pair_product(s, 58, 48);
    a[171] += pair_product(s, 58, 50);
    a[172] += pair_product(s, 58, 52);
    a[173] += pair_product(s, 58, 54);
    a[174] += pair_product(s, 58, 56);
    a[29] += pair_product(s, 58, 58);
    a[180] += pair_product(s, 60, 40);
    a[181] += pair_product(s, 60, 42);
    a[182] += pair_product(s, 60, 44);
    a[183] += pair_product(s, 60, 46);
    a[184] += pair_product(s, 60, 48);
    a[185] += pair_product(s, 60, 50);
    a[186] += pair_product(s, 60, 52);
    a[187] += pair_product(s, 60, 54);
    a[188] += pair_product(s, 60, 56);
    a[189] += pair_product(s, 60, 58);
    a[30] += pair_product(s, 60, 60);
    a[195] += pair_product(s, 62, 40);
    a[196] += pair_product(s, 62, 42);
    a[197] += pair_product(s, 62, 44);
    a[198] += pair_product(s, 62, 46);
    a[199] += pair_product(s, 62, 48);
    a[200] += pair_product(s, 62, 50);
    a[201] += pair_product(s, 62, 52);
    a[202] += pair_product(s, 62, 54);
    a[203] += pair_product(s, 62, 56);
    a[204] += pair_product(s, 62, 58);
    a[205] += pair_product(s, 62, 60);
    a[31] += pair_product(s, 62, 62);
    a[211] += pair_product(s, 64, 40);
    a[212] += pair_product(s, 64, 42);
    a[213] += pair_product(s, 64, 44);
    a[214] += pair_product(s, 64, 46);
    a[215] += pair_product(s, 64, 48);
    a[216] += pair_product(s, 64, 50);
    a[217] += pair_product(s, 64, 52);
    a[218] += pair_product(s, 64, 54);
    a[219] += pair_product(s, 64, 56);
    a[220] += pair_product(s, 64, 58);
    a[221] += pair_product(s, 64, 60);
    a[222] += pair_product(s, 64, 62);
    a[32] += pair_product(s, 64, 64);
    a[228] += pair_product(s, 66, 40);
    a[229] += pair_product(s, 66, 42);
    a[230] += pair_product(s, 66, 44);
    a[231] += pair_product(s, 66, 46);
    a[232] += pair_product(s, 66, 48);
    a[233] += pair_product(s, 66, 50);
    a[234] += pair_product(s, 66, 52);
    a[235] += pair_product(s, 66, 54);
    a[236] += pair_product(s, 66, 56);
    a[237] += pair_product(s, 66, 58);
    a[238] += pair_product(s, 66, 60);
    a[239] += pair_product(s, 66, 62);
    a[240] += pair_product(s, 66, 64);
    a[33] += pair_product(s, 66, 66);
    a[246] += pair_product(s, 68, 40);
    a[247] += pair_product(s, 68, 42);
    a[248] += pair_product(s, 68, 44);
    a[249] += pair_product(s, 68, 46);
    a[250] += pair_product(s, 68, 48);
    a[251] += pair_product(s, 68, 50);
    a[252] += pair_product(s, 68, 52);
    a[253] += pair_product(s, 68, 54);
    a[254] += pair_product(s, 68, 56);
    a[255] += pair_product(s, 68, 58);
    a[256] += pair_product(s, 68, 60);
    a[257] += pair_product(s, 68, 62);
    a[258] += pair_product(s, 68, 64);
    a[259] += pair_product(s, 68, 66);
    a[34] += pair_product(s, 68, 68);
    a[265] += pair_product(s, 70, 40);
    a[266] += pair_product(s, 70, 42);
    a[267] += pair_product(s, 70, 44);
    a[268] += pair_product(s, 70, 46);
    a[269] += pair_product(s, 70, 48);
    a[270] += pair_product(s, 70, 50);
    a[271] += pair_product(s, 70, 52);
    a[272] += pair_product(s, 70, 54);
    a[273] += pair_product(s, 70, 56);
    a[274] += pair_product(s, 70, 58);
    a[275] += pair_product(s, 70, 60);
    a[276] += pair_product(s, 70, 62);
    a[277] += pair_product(s, 70, 64);
    a[278] += pair_product(s, 70, 66);
    a[279] += pair_product(s, 70, 68);
    a[35] += pair_product(s, 70, 70);
    a[285] += pair_product(s, 72, 40);
    a[286] += pair_product(s, 72, 42);
    a[287] += pair_product(s, 72, 44);
    a[288] += pair_product(s, 72, 46);
    a[289] += pair_product(s, 72, 48);
    a[290] += pair_product(s, 72, 50);
    a[291] += pair_product(s, 72, 52);
    a[292] += pair_product(s, 72, 54);
    a[293] += pair_product(s, 72, 56);
    a[294] += pair_product(s, 72, 58);
    a[295] += pair_product(s, 72, 60);
    a[296] += pair_product(s, 72, 62);
    a[297] += pair_product(s, 72, 64);
    a[298] += pair_product(s, 72, 66);
    a[299] += pair_product(s, 72, 68);
    a[300] += pair_product(s, 72, 70);
    a[36] += pair_product(s, 72, 72);
    a[306] += pair_product(s, 74, 40);
    a[307] += pair_product(s, 74, 42);
    a[308] += pair_product(s, 74, 44);
    a[309] += pair_product(s, 74, 46);
    a[310] += pair_product(s, 74, 48);
    a[311] += pair_product(s, 74, 50);
    a[312] += pair_product(s, 74, 52);
    a[313] += pair_product(s, 74, 54);
    a[314] += pair_product(s, 74, 56);
    a[315] += pair_product(s, 74, 58);
    a[316] += pair_product(s, 74, 60);
    a[317] += pair_product(s, 74, 62);
    a[318] += pair_product(s, 74, 64);
    a[319] += pair_product(s, 74, 66);
    a[320] += pair_product(s, 74, 68);
    a[321] += pair_product(s, 74, 70);
    a[322] += pair_product(s, 74, 72);
    a[37] += pair_product(s, 74, 74);
    a[328] += pair_product(s, 76, 40);
    a[329] += pair_product(s, 76, 42);
    a[330] += pair_product(s, 76, 44);
    a[331] += pair_product(s, 76, 46);
    a[332] += pair_product(s, 76, 48);
    a[333] += pair_product(s, 76, 50);
    a[334] += pair_product(s, 76, 52);
    a[335] += pair_product(s, 76, 54);
    a[336] += pair_product(s, 76, 56);
    a[337] += pair_product(s, 76, 58);
    a[338] += pair_product(s, 76, 60);
    a[339] += pair_product(s, 76, 62);
    a[340] += pair_product(s, 76, 64);
    a[341] += pair_product(s, 76, 66);
    a[342] += pair_product(s, 76, 68);
    a[343] += pair_product(s, 76, 70);
    a[344] += pair_product(s, 76, 72);
    a[345] += pair_product(s, 76, 74);
    a[38] += pair_product(s, 76, 76);
    a[351] += pair_product(s, 78, 40);
    a[352] += pair_product(s, 78, 42);
    a[353] += pair_product(s, 78, 44);
    a[354] += pair_product(s, 78, 46);
    a[355] += pair_product(s, 78, 48);
    a[356] += pair_product(s, 78, 50);
    a[357] += pair_product(s, 78, 52);
    a[358] += pair_product(s, 78, 54);
    a[359] += pair_product(s, 78, 56);
    a[360] += pair_product(s, 78, 58);
    a[361] += pair_product(s, 78, 60);
    a[362] += pair_product(s, 78, 62);
    a[363] += pair_product(s, 78, 64);
    a[364] += pair_product(s, 78, 66);
    a[365] += pair_product(s, 78, 68);
    a[366] += pair_product(s, 78, 70);
    a[367] += pair_product(s, 78, 72);
    a[368] += pair_product(s, 78, 74);
    a[369] += pair_product(s, 78, 76);
    a[39] += pair_product(s, 78, 78);
    /* body 1 */
    a[0] += pair_product(s, 1, 1);
    a[40] += pair_product(s, 3, 1);
    a[1] += pair_product(s, 3, 3);
    a[41] += pair_product(s, 5, 1);
    a[42] += pair_product(s, 5, 3);
    a[2] += pair_product(s, 5, 5);
    a[80] += pair_product(s, 41, 1);
    a[81] += pair_product(s, 41, 3);
    a[82] += pair_product(s, 41, 5);
    a[20] += pair_product(s, 41, 41);
    a[85] += pair_product(s, 43, 1);
    a[86] += pair_product(s, 43, 3);
    a[87] += pair_product(s, 43, 5);
    a[90] += pair_product(s, 43, 41);
    a[21] += pair_product(s, 43, 43);
    a[91] += pair_product(s, 45, 1);
    a[92] += pair_product(s, 45, 3);
    a[93] += pair_product(s, 45, 5);
    a[96] += pair_product(s, 45, 41);
    a[97] += pair_product(s, 45, 43);
    a[22] += pair_product(s, 45, 45);
    a[98] += pair_product(s, 47, 1);
    a[99] += pair_product(s, 47, 3);
    a[100] += pair_product(s, 47, 5);
    a[103] += pair_product(s, 47, 41);
    a[104] += pair_product(s, 47, 43);
    a[105] += pair_product(s, 47, 45);
    a[23] += pair_product(s, 47, 47);
    a[106] += pair_product(s, 49, 1);
    a[107] += pair_product(s, 49, 3);
    a[108] += pair_product(s, 49, 5);
    a[111] += pair_product(s, 49, 41);
    a[112] += pair_product(s, 49, 43);
    a[113] += pair_product(s, 49, 45);
    a[114] += pair_product(s, 49, 47);
    a[24] += pair_product(s, 49, 49);
    /* body 2 */
    a[3] += pair_product(s, 7, 7);
    a[43] += pair_product(s, 9, 7);
    a[4] += pair_product(s, 9, 9);
    a[44] += pair_product(s, 11, 7);
    a[45] += pair_product(s, 11, 9);
    a[5] += pair_product(s, 11, 11);
    a[115] += pair_product(s, 51, 7);
    a[116] += pair_product(s, 51, 9);
    a[117] += pair_product(s, 51, 11);
    a[25] += pair_product(s, 51, 51);
    a[125] += pair_product(s, 53, 7);
    a[126] += pair_product(s, 53, 9);
    a[127] += pair_product(s, 53, 11);
    a[135] += pair_product(s, 53, 51);
    a[26] += pair_product(s, 53, 53);
    a[136] += pair_product(s, 55, 7);
    a[137] += pair_product(s, 55, 9);
    a[138] += pair_product(s, 55, 11);
    a[146] += pair_product(s, 55, 51);
    a[147] += pair_product(s, 55, 53);
    a[27] += pair_product(s, 55, 55);
    a[148] += pair_product(s, 57, 7);
    a[149] += pair_product(s, 57, 9);
    a[150] += pair_product(s, 57, 11);
    a[158] += pair_product(s, 57, 51);
    a[159] += pair_product(s, 57, 53);
    a[160] += pair_product(s, 57, 55);
    a[28] += pair_product(s, 57, 57);
    a[161] += pair_product(s, 59, 7);
    a[162] += pair_product(s, 59, 9);
    a[163] += pair_product(s, 59, 11);
    a[171] += pair_product(s, 59, 51);
    a[172] += pair_product(s, 59, 53);
    a[173] += pair_product(s, 59, 55);
    a[174] += pair_product(s, 59, 57);
    a[29] += pair_product(s, 59, 59);
    /* body 3 */
    a[0] += pair_product(s, 0, 0);
    a[40] += pair_product(s, 2, 0);
    a[1] += pair_product(s, 2, 2);
    a[41] += pair_product(s, 4, 0);
    a[42] += pair_product(s, 4, 2);
    a[2] += pair_product(s, 4, 4);
    /* body 4 */
    a[3] += pair_product(s, 6, 6);
    a[43] += pair_product(s, 8, 6);
    a[4] += pair_product(s, 8, 8);
    a[44] += pair_product(s, 10, 6);
    a[45] += pair_product(s, 10, 8);
    a[5] += pair_product(s, 10, 10);
    /* body 5 */
    a[10] += pair_product(s, 21, 21);
    a[60] += pair_product(s, 23, 21);
    a[11] += pair_product(s, 23, 23);
    a[61] += pair_product(s, 25, 21);
    a[62] += pair_product(s, 25, 23);
    a[12] += pair_product(s, 25, 25);
    a[175] += pair_product(s, 61, 21);
    a[176] += pair_product(s, 61, 23);
    a[177] += pair_product(s, 61, 25);
    a[30] += pair_product(s, 61, 61);
    a[190] += pair_product(s, 63, 21);
    a[191] += pair_product(s, 63, 23);
    a[192] += pair_product(s, 63, 25);
    a[205] += pair_product(s, 63, 61);
    a[31] += pair_product(s, 63, 63);
    a[206] += pair_product(s, 65, 21);
    a[207] += pair_product(s, 65, 23);
    a[208] += pair_product(s, 65, 25);
    a[221] += pair_product(s, 65, 61);
    a[222] += pair_product(s, 65, 63);
    a[32] += pair_product(s, 65, 65);
    a[223] += pair_product(s, 67, 21);
    a[224] += pair_product(s, 67, 23);
    a[225] += pair_product(s, 67, 25);
    a[238] += pair_product(s, 67, 61);
    a[239] += pair_product(s, 67, 63);
    a[240] += pair_product(s, 67, 65);
    a[33] += pair_product(s, 67, 67);
    a[241] += pair_product(s, 69, 21);
    a[242] += pair_product(s, 69, 23);
    a[243] += pair_product(s, 69, 25);
    a[256] += pair_product(s, 69, 61);
    a[257] += pair_product(s, 69, 63);
    a[258] += pair_product(s, 69, 65);
    a[259] += pair_product(s, 69, 67);
    a[34] += pair_product(s, 69, 69);
    /* body 6 */
    a[13] += pair_product(s, 27, 27);
    a[63] += pair_product(s, 29, 27);
    a[14] += pair_product(s, 29, 29);
    a[64] += pair_product(s, 31, 27);
    a[65] += pair_product(s, 31, 29);
    a[15] += pair_product(s, 31, 31);
    a[260] += pair_product(s, 71, 27);
    a[261] += pair_product(s, 71, 29);
    a[262] += pair_product(s, 71, 31);
    a[35] += pair_product(s, 71, 71);
    a[280] += pair_product(s, 73, 27);
    a[281] += pair_product(s, 73, 29);
    a[282] += pair_product(s, 73, 31);
    a[300] += pair_product(s, 73, 71);
    a[36] += pair_product(s, 73, 73);
    a[301] += pair_product(s, 75, 27);
    a[302] += pair_product(s, 75, 29);
    a[303] += pair_product(s, 75, 31);
    a[321] += pair_product(s, 75, 71);
    a[322] += pair_product(s, 75, 73);
    a[37] += pair_product(s, 75, 75);
    a[323] += pair_product(s, 77, 27);
    a[324] += pair_product(s, 77, 29);
    a[325] += pair_product(s, 77, 31);
    a[343] += pair_product(s, 77, 71);
    a[344] += pair_product(s, 77, 73);
    a[345] += pair_product(s, 77, 75);
    a[38] += pair_product(s, 77, 77);
    a[346] += pair_product(s, 79, 27);
    a[347] += pair_product(s, 79, 29);
    a[348] += pair_product(s, 79, 31);
    a[366] += pair_product(s, 79, 71);
    a[367] += pair_product(s, 79, 73);
    a[368] += pair_product(s, 79, 75);
    a[369] += pair_product(s, 79, 77);
    a[39] += pair_product(s, 79, 79);
    /* body 7 */
    a[10] += pair_product(s, 20, 20);
    a[60] += pair_product(s, 22, 20);
    a[11] += pair_product(s, 22, 22);
    a[61] += pair_product(s, 24, 20);
    a[62] += pair_product(s, 24, 22);
    a[12] += pair_product(s, 24, 24);
    /* body 8 */
    a[13] += pair_product(s, 26, 26);
    a[63] += pair_product(s, 28, 26);
    a[14] += pair_product(s, 28, 28);
    a[64] += pair_product(s, 30, 26);
    a[65] += pair_product(s, 30, 28);
    a[15] += pair_product(s, 30, 30);
    /* The pairs with a hinge's row, which has no linear part: their angular part only. */
    /* body 1 */
    a[46] += pair_product_angular(s, 13, 1);
    a[47] += pair_product_angular(s, 13, 3);
    a[48] += pair_product_angular(s, 13, 5);
    a[6] += pair_product_angular(s, 13, 13);
    a[49] += pair_product_angular(s, 15, 1);
    a[50] += pair_product_angular(s, 15, 3);
    a[51] += pair_product_angular(s, 15, 5);
    a[52] += pair_product_angular(s, 15, 13);
    a[7] += pair_product_angular(s, 15, 15);
    a[83] += pair_product_angular(s, 41, 13);
    a[84] += pair_product_angular(s, 41, 15);
    a[88] += pair_product_angular(s, 43, 13);
    a[89] += pair_product_angular(s, 43, 15);
    a[94] += pair_product_angular(s, 45, 13);
    a[95] += pair_product_angular(s, 45, 15);
    a[101] += pair_product_angular(s, 47, 13);
    a[102] += pair_product_angular(s, 47, 15);
    a[109] += pair_product_angular(s, 49, 13);
    a[110] += pair_product_angular(s, 49, 15);
    /* body 2 */
    a[53] += pair_product_angular(s, 17, 7);
    a[54] += pair_product_angular(s, 17, 9);
    a[55] += pair_product_angular(s, 17, 11);
    a[8] += pair_product_angular(s, 17, 17);
    a[56] += pair_product_angular(s, 19, 7);
    a[57] += pair_product_angular(s, 19, 9);
    a[58] += pair_product_angular(s, 19, 11);
    a[59] += pair_product_angular(s, 19, 17);
    a[9] += pair_product_angular(s, 19, 19);
    a[118] += pair_product_angular(s, 51, 17);
    a[119] += pair_product_angular(s, 51, 19);
    a[128] += pair_product_angular(s, 53, 17);
    a[129] += pair_product_angular(s, 53, 19);
    a[139] += pair_product_angular(s, 55, 17);
    a[140] += pair_product_angular(s, 55, 19);
    a[151] += pair_product_angular(s, 57, 17);
    a[152] += pair_product_angular(s, 57, 19);
    a[164] += pair_product_angular(s, 59, 17);
    a[165] += pair_product_angular(s, 59, 19);
    /* body 3 */
    a[46] += pair_product_angular(s, 12, 0);
    a[47] += pair_product_angular(s, 12, 2);
    a[48] += pair_product_angular(s, 12, 4);
    a[6] += pair_product_angular(s, 12, 12);
    a[49] += pair_product_angular(s, 14, 0);
    a[50] += pair_product_angular(s, 14, 2);
    a[51] += pair_product_angular(s, 14, 4);
    a[52] += pair_product_angular(s, 14, 12);
    a[7] += pair_product_angular(s, 14, 14);
    /* body 4 */
    a[53] += pair_product_angular(s, 16, 6);
    a[54] += pair_product_angular(s, 16, 8);
    a[55] += pair_product_angular(s, 16, 10);
    a[8] += pair_product_angular(s, 16, 16);
    a[56] += pair_product_angular(s, 18, 6);
    a[57] += pair_product_angular(s, 18, 8);
    a[58] += pair_product_angular(s, 18, 10);
    a[59] += pair_product_angular(s, 18, 16);
    a[9] += pair_product_angular(s, 18, 18);
    /* body 5 */
    a[66] += pair_product_angular(s, 33, 21);
    a[67] += pair_product_angular(s, 33, 23);
    a[68] += pair_product_angular(s, 33, 25);
    a[16] += pair_product_angular(s, 33, 33);
    a[69] += pair_product_angular(s, 35, 21);
    a[70] += pair_product_angular(s, 35, 23);
    a[71] += pair_product_angular(s, 35, 25);
    a[72] += pair_product_angular(s, 35, 33);
    a[17] += pair_product_angular(s, 35, 35);
    a[178] += pair_product_angular(s, 61, 33);
    a[179] += pair_product_angular(s, 61, 35);
    a[193] += pair_product_angular(s, 63, 33);
    a[194] += pair_product_angular(s, 63, 35);
    a[209] += pair_product_angular(s, 65, 33);
    a[210] += pair_product_angular(s, 65, 35);
    a[226] += pair_product_angular(s, 67, 33);
    a[227] += pair_product_angular(s, 67, 35);
    a[244] += pair_product_angular(s, 69, 33);
    a[245] += pair_product_angular(s, 69, 35);
    /* body 6 */
    a[73] += pair_product_angular(s, 37, 27);
    a[74] += pair_product_angular(s, 37, 29);
    a[75] += pair_product_angular(s, 37, 31);
    a[18] += pair_product_angular(s, 37, 37);
    a[76] += pair_product_angular(s, 39, 27);
    a[77] += pair_product_angular(s, 39, 29);
    a[78] += pair_product_angular(s, 39, 31);
    a[79] += pair_product_angular(s, 39, 37);
    a[19] += pair_product_angular(s, 39, 39);
    a[263] += pair_product_angular(s, 71, 37);
    a[264] += pair_product_angular(s, 71, 39);
    a[283] += pair_product_angular(s, 73, 37);
    a[284] += pair_product_angular(s, 73, 39);
    a[304] += pair_product_angular(s, 75, 37);
    a[305] += pair_product_angular(s, 75, 39);
    a[326] += pair_product_angular(s, 77, 37);
    a[327] += pair_product_angular(s, 77, 39);
    a[349] += pair_product_angular(s, 79, 37);
    a[350] += pair_product_angular(s, 79, 39);
    /* body 7 */
    a[66] += pair_product_angular(s, 32, 20);
    a[67] += pair_product_angular(s, 32, 22);
    a[68] += pair_product_angular(s, 32, 24);
    a[16] += pair_product_angular(s, 32, 32);
    a[69] += pair_product_angular(s, 34, 20);
    a[70] += pair_product_angular(s, 34, 22);
    a[71] += pair_product_angular(s, 34, 24);
    a[72] += pair_product_angular(s, 34, 32);
    a[17] += pair_product_angular(s, 34, 34);
    /* body 8 */
    a[73] += pair_product_angular(s, 36, 26);
    a[74] += pair_product_angular(s, 36, 28);
    a[75] += pair_product_angular(s, 36, 30);
    a[18] += pair_product_angular(s, 36, 36);
    a[76] += pair_product_angular(s, 38, 26);
    a[77] += pair_product_angular(s, 38, 28);
    a[78] += pair_product_angular(s, 38, 30);
    a[79] += pair_product_angular(s, 38, 36);
    a[19] += pair_product_angular(s, 38, 38);
}

/* Pattern 0's A = L D L^T, column by column: D of the column and its inverse, then (L D) and L of each row
   below it. Then L y = b, y / D and L^T lambda = y / D (lambda in y). */
static void pattern0_factor_and_solve(MbSys *s) {
    /* a: A's diagonal; ld: its entries below the diagonal, which become those of L D; l: L's; id: 1 / D */
    mbreal *a = s->a, *ld = s->a + 40, *l = s->lv, *id = s->id, *y = s->lam;
    const mbreal *b = s->rhs;
    mbreal d;
    /* column 0 */
    d = a[0];
    id[0] = 1 / d;
    l[0] = ld[0] * id[0];
    l[1] = ld[1] * id[0];
    l[6] = ld[6] * id[0];
    l[9] = ld[9] * id[0];
    l[40] = ld[40] * id[0];
    l[45] = ld[45] * id[0];
    l[51] = ld[51] * id[0];
    l[58] = ld[58] * id[0];
    l[66] = ld[66] * id[0];
    /* column 1 */
    d = a[1] - l[0] * ld[0];
    id[1] = 1 / d;
    ld[2] = ld[2] - l[1] * ld[0];
    l[2] = ld[2] * id[1];
    ld[7] = ld[7] - l[6] * ld[0];
    l[7] = ld[7] * id[1];
    ld[10] = ld[10] - l[9] * ld[0];
    l[10] = ld[10] * id[1];
    ld[41] = ld[41] - l[40] * ld[0];
    l[41] = ld[41] * id[1];
    ld[46] = ld[46] - l[45] * ld[0];
    l[46] = ld[46] * id[1];
    ld[52] = ld[52] - l[51] * ld[0];
    l[52] = ld[52] * id[1];
    ld[59] = ld[59] - l[58] * ld[0];
    l[59] = ld[59] * id[1];
    ld[67] = ld[67] - l[66] * ld[0];
    l[67] = ld[67] * id[1];
    /* column 2 */
    d = a[2] - l[1] * ld[1] - l[2] * ld[2];
    id[2] = 1 / d;
    ld[8] = ld[8] - l[6] * ld[1] - l[7] * ld[2];
    l[8] = ld[8] * id[2];
    ld[11] = ld[11] - l[9] * ld[1] - l[10] * ld[2];
    l[11] = ld[11] * id[2];
    ld[42] = ld[42] - l[40] * ld[1] - l[41] * ld[2];
    l[42] = ld[42] * id[2];
    ld[47] = ld[47] - l[45] * ld[1] - l[46] * ld[2];
    l[47] = ld[47] * id[2];
    ld[53] = ld[53] - l[51] * ld[1] - l[52] * ld[2];
    l[53] = ld[53] * id[2];
    ld[60] = ld[60] - l[58] * ld[1] - l[59] * ld[2];
    l[60] = ld[60] * id[2];
    ld[68] = ld[68] - l[66] * ld[1] - l[67] * ld[2];
    l[68] = ld[68] * id[2];
    /* column 3 */
    d = a[3];
    id[3] = 1 / d;
    l[3] = ld[3] * id[3];
    l[4] = ld[4] * id[3];
    l[13] = ld[13] * id[3];
    l[16] = ld[16] * id[3];
    l[75] = ld[75] * id[3];
    l[85] = ld[85] * id[3];
    l[96] = ld[96] * id[3];
    l[108] = ld[108] * id[3];
    l[121] = ld[121] * id[3];
    /* column 4 */
    d = a[4] - l[3] * ld[3];
    id[4] = 1 / d;
    ld[5] = ld[5] - l[4] * ld[3];
    l[5] = ld[5] * id[4];
    ld[14] = ld[14] - l[13] * ld[3];
    l[14] = ld[14] * id[4];
    ld[17] = ld[17] - l[16] * ld[3];
    l[17] = ld[17] * id[4];
    ld[76] = ld[76] - l[75] * ld[3];
    l[76] = ld[76] * id[4];
    ld[86] = ld[86] - l[85] * ld[3];
    l[86] = ld[86] * id[4];
    ld[97] = ld[97] - l[96] * ld[3];
    l[97] = ld[97] * id[4];
    ld[109] = ld[109] - l[108] * ld[3];
    l[109] = ld[109] * id[4];
    ld[122] = ld[122] - l[121] * ld[3];
    l[122] = ld[122] * id[4];
    /* column 5 */
    d = a[5] - l[4] * ld[4] - l[5] * ld[5];
    id[5] = 1 / d;
    ld[15] = ld[15] - l[13] * ld[4] - l[14] * ld[5];
    l[15] = ld[15] * id[5];
    ld[18] = ld[18] - l[16] * ld[4] - l[17] * ld[5];
    l[18] = ld[18] * id[5];
    ld[77] = ld[77] - l[75] * ld[4] - l[76] * ld[5];
    l[77] = ld[77] * id[5];
    ld[87] = ld[87] - l[85] * ld[4] - l[86] * ld[5];
    l[87] = ld[87] * id[5];
    ld[98] = ld[98] - l[96] * ld[4] - l[97] * ld[5];
    l[98] = ld[98] * id[5];
    ld[110] = ld[110] - l[108] * ld[4] - l[109] * ld[5];
    l[110] = ld[110] * id[5];
    ld[123] = ld[123] - l[121] * ld[4] - l[122] * ld[5];
    l[123] = ld[123] * id[5];
    /* column 6 */
    d = a[6] - l[6] * ld[6] - l[7] * ld[7] - l[8] * ld[8];
    id[6] = 1 / d;
    ld[12] = ld[12] - l[9] * ld[6] - l[10] * ld[7] - l[11] * ld[8];
    l[12] = ld[12] * id[6];
    ld[43] = ld[43] - l[40] * ld[6] - l[41] * ld[7] - l[42] * ld[8];
    l[43] = ld[43] * id[6];
    ld[48] = ld[48] - l[45] * ld[6] - l[46] * ld[7] - l[47] * ld[8];
    l[48] = ld[48] * id[6];
    ld[54] = ld[54] - l[51] * ld[6] - l[52] * ld[7] - l[53] * ld[8];
    l[54] = ld[54] * id[6];
    ld[61] = ld[61] - l[58] * ld[6] - l[59] * ld[7] - l[60] * ld[8];
    l[61] = ld[61] * id[6];
    ld[69] = ld[69] - l[66] * ld[6] - l[67] * ld[7] - l[68] * ld[8];
    l[69] = ld[69] * id[6];
    /* column 7 */
    d = a[7] - l[9] * ld[9] - l[10] * ld[10] - l[11] * ld[11] - l[12] * ld[12];
    id[7] = 1 / d;
    ld[44] = ld[44] - l[40] * ld[9] - l[41] * ld[10] - l[42] * ld[11] - l[43] * ld[12];
    l[44] = ld[44] * id[7];
    ld[49] = ld[49] - l[45] * ld[9] - l[46] * ld[10] - l[47] * ld[11] - l[48] * ld[12];
    l[49] = ld[49] * id[7];
    ld[55] = ld[55] - l[51] * ld[9] - l[52] * ld[10] - l[53] * ld[11] - l[54] * ld[12];
    l[55] = ld[55] * id[7];
    ld[62] = ld[62] - l[58] * ld[9] - l[59] * ld[10] - l[60] * ld[11] - l[61] * ld[12];
    l[62] = ld[62] * id[7];
    ld[70] = ld[70] - l[66] * ld[9] - l[67] * ld[10] - l[68] * ld[11] - l[69] * ld[12];
    l[70] = ld[70] * id[7];
    /* column 8 */
    d = a[8] - l[13] * ld[13] - l[14] * ld[14] - l[15] * ld[15];
    id[8] = 1 / d;
    ld[19] = ld[19] - l[16] * ld[13] - l[17] * ld[14] - l[18] * ld[15];
    l[19] = ld[19] * id[8];
    ld[78] = ld[78] - l[75] * ld[13] - l[76] * ld[14] - l[77] * ld[15];
    l[78] = ld[78] * id[8];
    ld[88] = ld[88] - l[85] * ld[13] - l[86] * ld[14] - l[87] * ld[15];
    l[88] = ld[88] * id[8];
    ld[99] = ld[99] - l[96] * ld[13] - l[97] * ld[14] - l[98] * ld[15];
    l[99] = ld[99] * id[8];
    ld[111] = ld[111] - l[108] * ld[13] - l[109] * ld[14] - l[110] * ld[15];
    l[111] = ld[111] * id[8];
    ld[124] = ld[124] - l[121] * ld[13] - l[122] * ld[14] - l[123] * ld[15];
    l[124] = ld[124] * id[8];
    /* column 9 */
    d = a[9] - l[16] * ld[16] - l[17] * ld[17] - l[18] * ld[18] - l[19] * ld[19];
    id[9] = 1 / d;
    ld[79] = ld[79] - l[75] * ld[16] - l[76] * ld[17] - l[77] * ld[18] - l[78] * ld[19];
    l[79] = ld[79] * id[9];
    ld[89] = ld[89] - l[85] * ld[16] - l[86] * ld[17] - l[87] * ld[18] - l[88] * ld[19];
    l[89] = ld[89] * id[9];
    ld[100] = ld[100] - l[96] * ld[16] - l[97] * ld[17] - l[98] * ld[18] - l[99] * ld[19];
    l[100] = ld[100] * id[9];
    ld[112] = ld[112] - l[108] * ld[16] - l[109] * ld[17] - l[110] * ld[18] - l[111] * ld[19];
    l[112] = ld[112] * id[9];
    ld[125] = ld[125] - l[121] * ld[16] - l[122] * ld[17] - l[123] * ld[18] - l[124] * ld[19];
    l[125] = ld[125] * id[9];
    /* column 10 */
    d = a[10];
    id[10] = 1 / d;
    l[20] = ld[20] * id[10];
    l[21] = ld[21] * id[10];
    l[26] = ld[26] * id[10];
    l[29] = ld[29] * id[10];
    l[135] = ld[135] * id[10];
    l[150] = ld[150] * id[10];
    l[166] = ld[166] * id[10];
    l[183] = ld[183] * id[10];
    l[201] = ld[201] * id[10];
    /* column 11 */
    d = a[11] - l[20] * ld[20];
    id[11] = 1 / d;
    ld[22] = ld[22] - l[21] * ld[20];
    l[22] = ld[22] * id[11];
    ld[27] = ld[27] - l[26] * ld[20];
    l[27] = ld[27] * id[11];
    ld[30] = ld[30] - l[29] * ld[20];
    l[30] = ld[30] * id[11];
    ld[136] = ld[136] - l[135] * ld[20];
    l[136] = ld[136] * id[11];
    ld[151] = ld[151] - l[150] * ld[20];
    l[151] = ld[151] * id[11];
    ld[167] = ld[167] - l[166] * ld[20];
    l[167] = ld[167] * id[11];
    ld[184] = ld[184] - l[183] * ld[20];
    l[184] = ld[184] * id[11];
    ld[202] = ld[202] - l[201] * ld[20];
    l[202] = ld[202] * id[11];
    /* column 12 */
    d = a[12] - l[21] * ld[21] - l[22] * ld[22];
    id[12] = 1 / d;
    ld[28] = ld[28] - l[26] * ld[21] - l[27] * ld[22];
    l[28] = ld[28] * id[12];
    ld[31] = ld[31] - l[29] * ld[21] - l[30] * ld[22];
    l[31] = ld[31] * id[12];
    ld[137] = ld[137] - l[135] * ld[21] - l[136] * ld[22];
    l[137] = ld[137] * id[12];
    ld[152] = ld[152] - l[150] * ld[21] - l[151] * ld[22];
    l[152] = ld[152] * id[12];
    ld[168] = ld[168] - l[166] * ld[21] - l[167] * ld[22];
    l[168] = ld[168] * id[12];
    ld[185] = ld[185] - l[183] * ld[21] - l[184] * ld[22];
    l[185] = ld[185] * id[12];
    ld[203] = ld[203] - l[201] * ld[21] - l[202] * ld[22];
    l[203] = ld[203] * id[12];
    /* column 13 */
    d = a[13];
    id[13] = 1 / d;
    l[23] = ld[23] * id[13];
    l[24] = ld[24] * id[13];
    l[33] = ld[33] * id[13];
    l[36] = ld[36] * id[13];
    l[220] = ld[220] * id[13];
    l[240] = ld[240] * id[13];
    l[261] = ld[261] * id[13];
    l[283] = ld[283] * id[13];
    l[306] = ld[306] * id[13];
    /* column 14 */
    d = a[14] - l[23] * ld[23];
    id[14] = 1 / d;
    ld[25] = ld[25] - l[24] * ld[23];
    l[25] = ld[25] * id[14];
    ld[34] = ld[34] - l[33] * ld[23];
    l[34] = ld[34] * id[14];
    ld[37] = ld[37] - l[36] * ld[23];
    l[37] = ld[37] * id[14];
    ld[221] = ld[221] - l[220] * ld[23];
    l[221] = ld[221] * id[14];
    ld[241] = ld[241] - l[240] * ld[23];
    l[241] = ld[241] * id[14];
    ld[262] = ld[262] - l[261] * ld[23];
    l[262] = ld[262] * id[14];
    ld[284] = ld[284] - l[283] * ld[23];
    l[284] = ld[284] * id[14];
    ld[307] = ld[307] - l[306] * ld[23];
    l[307] = ld[307] * id[14];
    /* column 15 */
    d = a[15] - l[24] * ld[24] - l[25] * ld[25];
    id[15] = 1 / d;
    ld[35] = ld[35] - l[33] * ld[24] - l[34] * ld[25];
    l[35] = ld[35] * id[15];
    ld[38] = ld[38] - l[36] * ld[24] - l[37] * ld[25];
    l[38] = ld[38] * id[15];
    ld[222] = ld[222] - l[220] * ld[24] - l[221] * ld[25];
    l[222] = ld[222] * id[15];
    ld[242] = ld[242] - l[240] * ld[24] - l[241] * ld[25];
    l[242] = ld[242] * id[15];
    ld[263] = ld[263] - l[261] * ld[24] - l[262] * ld[25];
    l[263] = ld[263] * id[15];
    ld[285] = ld[285] - l[283] * ld[24] - l[284] * ld[25];
    l[285] = ld[285] * id[15];
    ld[308] = ld[308] - l[306] * ld[24] - l[307] * ld[25];
    l[308] = ld[308] * id[15];
    /* column 16 */
    d = a[16] - l[26] * ld[26] - l[27] * ld[27] - l[28] * ld[28];
    id[16] = 1 / d;
    ld[32] = ld[32] - l[29] * ld[26] - l[30] * ld[27] - l[31] * ld[28];
    l[32] = ld[32] * id[16];
    ld[138] = ld[138] - l[135] * ld[26] - l[136] * ld[27] - l[137] * ld[28];
    l[138] = ld[138] * id[16];
    ld[153] = ld[153] - l[150] * ld[26] - l[151] * ld[27] - l[152] * ld[28];
    l[153] = ld[153] * id[16];
    ld[169] = ld[169] - l[166] * ld[26] - l[167] * ld[27] - l[168] * ld[28];
    l[169] = ld[169] * id[16];
    ld[186] = ld[186] - l[183] * ld[26] - l[184] * ld[27] - l[185] * ld[28];
    l[186] = ld[186] * id[16];
    ld[204] = ld[204] - l[201] * ld[26] - l[202] * ld[27] - l[203] * ld[28];
    l[204] = ld[204] * id[16];
    /* column 17 */
    d = a[17] - l[29] * ld[29] - l[30] * ld[30] - l[31] * ld[31] - l[32] * ld[32];
    id[17] = 1 / d;
    ld[139] = ld[139] - l[135] * ld[29] - l[136] * ld[30] - l[137] * ld[31] - l[138] * ld[32];
    l[139] = ld[139] * id[17];
    ld[154] = ld[154] - l[150] * ld[29] - l[151] * ld[30] - l[152] * ld[31] - l[153] * ld[32];
    l[154] = ld[154] * id[17];
    ld[170] = ld[170] - l[166] * ld[29] - l[167] * ld[30] - l[168] * ld[31] - l[169] * ld[32];
    l[170] = ld[170] * id[17];
    ld[187] = ld[187] - l[183] * ld[29] - l[184] * ld[30] - l[185] * ld[31] - l[186] * ld[32];
    l[187] = ld[187] * id[17];
    ld[205] = ld[205] - l[201] * ld[29] - l[202] * ld[30] - l[203] * ld[31] - l[204] * ld[32];
    l[205] = ld[205] * id[17];
    /* column 18 */
    d = a[18] - l[33] * ld[33] - l[34] * ld[34] - l[35] * ld[35];
    id[18] = 1 / d;
    ld[39] = ld[39] - l[36] * ld[33] - l[37] * ld[34] - l[38] * ld[35];
    l[39] = ld[39] * id[18];
    ld[223] = ld[223] - l[220] * ld[33] - l[221] * ld[34] - l[222] * ld[35];
    l[223] = ld[223] * id[18];
    ld[243] = ld[243] - l[240] * ld[33] - l[241] * ld[34] - l[242] * ld[35];
    l[243] = ld[243] * id[18];
    ld[264] = ld[264] - l[261] * ld[33] - l[262] * ld[34] - l[263] * ld[35];
    l[264] = ld[264] * id[18];
    ld[286] = ld[286] - l[283] * ld[33] - l[284] * ld[34] - l[285] * ld[35];
    l[286] = ld[286] * id[18];
    ld[309] = ld[309] - l[306] * ld[33] - l[307] * ld[34] - l[308] * ld[35];
    l[309] = ld[309] * id[18];
    /* column 19 */
    d = a[19] - l[36] * ld[36] - l[37] * ld[37] - l[38] * ld[38] - l[39] * ld[39];
    id[19] = 1 / d;
    ld[224] = ld[224] - l[220] * ld[36] - l[221] * ld[37] - l[222] * ld[38] - l[223] * ld[39];
    l[224] = ld[224] * id[19];
    ld[244] = ld[244] - l[240] * ld[36] - l[241] * ld[37] - l[242] * ld[38] - l[243] * ld[39];
    l[244] = ld[244] * id[19];
    ld[265] = ld[265] - l[261] * ld[36] - l[262] * ld[37] - l[263] * ld[38] - l[264] * ld[39];
    l[265] = ld[265] * id[19];
    ld[287] = ld[287] - l[283] * ld[36] - l[284] * ld[37] - l[285] * ld[38] - l[286] * ld[39];
    l[287] = ld[287] * id[19];
    ld[310] = ld[310] - l[306] * ld[36] - l[307] * ld[37] - l[308] * ld[38] - l[309] * ld[39];
    l[310] = ld[310] * id[19];
    /* column 20 */
    d = a[20] - l[40] * ld[40] - l[41] * ld[41] - l[42] * ld[42] - l[43] * ld[43] - l[44] * ld[44];
    id[20] = 1 / d;
    ld[50] = ld[50] - l[45] * ld[40] - l[46] * ld[41] - l[47] * ld[42] - l[48] * ld[43] - l[49] * ld[44];
    l[50] = ld[50] * id[20];
    ld[56] = ld[56] - l[51] * ld[40] - l[52] * ld[41] - l[53] * ld[42] - l[54] * ld[43] - l[55] * ld[44];
    l[56] = ld[56] * id[20];
    ld[63] = ld[63] - l[58] * ld[40] - l[59] * ld[41] - l[60] * ld[42] - l[61] * ld[43] - l[62] * ld[44];
    l[63] = ld[63] * id[20];
    ld[71] = ld[71] - l[66] * ld[40] - l[67] * ld[41] - l[68] * ld[42] - l[69] * ld[43] - l[70] * ld[44];
    l[71] = ld[71] * id[20];
    l[80] = ld[80] * id[20];
    l[90] = ld[90] * id[20];
    l[101] = ld[101] * id[20];
    l[113] = ld[113] * id[20];
    l[126] = ld[126] * id[20];
    l[140] = ld[140] * id[20];
    l[155] = ld[155] * id[20];
    l[171] = ld[171] * id[20];
    l[188] = ld[188] * id[20];
    l[206] = ld[206] * id[20];
    l[225] = ld[225] * id[20];
    l[245] = ld[245] * id[20];
    l[266] = ld[266] * id[20];
    l[288] = ld[288] * id[20];
    l[311] = ld[311] * id[20];
    /* column 21 */
    d = a[21] - l[45] * ld[45] - l[46] * ld[46] - l[47] * ld[47] - l[48] * ld[48] - l[49] * ld[49] - l[50] * ld[50];
    id[21] = 1 / d;
    ld[57] = ld[57] - l[51] * ld[45] - l[52] * ld[46] - l[53] * ld[47] - l[54] * ld[48] - l[55] * ld[49]
        - l[56] * ld[50];
    l[57] = ld[57] * id[21];
    ld[64] = ld[64] - l[58] * ld[45] - l[59] * ld[46] - l[60] * ld[47] - l[61] * ld[48] - l[62] * ld[49]
        - l[63] * ld[50];
    l[64] = ld[64] * id[21];
    ld[72] = ld[72] - l[66] * ld[45] - l[67] * ld[46] - l[68] * ld[47] - l[69] * ld[48] - l[70] * ld[49]
        - l[71] * ld[50];
    l[72] = ld[72] * id[21];
    ld[81] = ld[81] - l[80] * ld[50];
    l[81] = ld[81] * id[21];
    ld[91] = ld[91] - l[90] * ld[50];
    l[91] = ld[91] * id[21];
    ld[102] = ld[102] - l[101] * ld[50];
    l[102] = ld[102] * id[21];
    ld[114] = ld[114] - l[113] * ld[50];
    l[114] = ld[114] * id[21];
    ld[127] = ld[127] - l[126] * ld[50];
    l[127] = ld[127] * id[21];
    ld[141] = ld[141] - l[140] * ld[50];
    l[141] = ld[141] * id[21];
    ld[156] = ld[156] - l[155] * ld[50];
    l[156] = ld[156] * id[21];
    ld[172] = ld[172] - l[171] * ld[50];
    l[172] = ld[172] * id[21];
    ld[189] = ld[189] - l[188] * ld[50];
    l[189] = ld[189] * id[21];
    ld[207] = ld[207] - l[206] * ld[50];
    l[207] = ld[207] * id[21];
    ld[226] = ld[226] - l[225] * ld[50];
    l[226] = ld[226] * id[21];
    ld[246] = ld[246] - l[245] * ld[50];
    l[246] = ld[246] * id[21];
    ld[267] = ld[267] - l[266] * ld[50];
    l[267] = ld[267] * id[21];
    ld[289] = ld[289] - l[288] * ld[50];
    l[289] = ld[289] * id[21];
    ld[312] = ld[312] - l[311] * ld[50];
    l[312] = ld[312] * id[21];
    /* column 22 */
    d = a[22] - l[51] * ld[51] - l[52] * ld[52] - l[53] * ld[53] - l[54] * ld[54] - l[55] * ld[55] - l[56] * ld[56]
        - l[57] * ld[57];
    id[22] = 1 / d;
    ld[65] = ld[65] - l[58] * ld[51] - l[59] * ld[52] - l[60] * ld[53] - l[61] * ld[54] - l[62] * ld[55]
        - l[63] * ld[56] - l[64] * ld[57];
    l[65] = ld[65] * id[22];
    ld[73] = ld[73] - l[66] * ld[51] - l[67] * ld[52] - l[68] * ld[53] - l[69] * ld[54] - l[70] * ld[55]
        - l[71] * ld[56] - l[72] * ld[57];
    l[73] = ld[73] * id[22];
    ld[82] = ld[82] - l[80] * ld[56] - l[81] * ld[57];
    l[82] = ld[82] * id[22];
    ld[92] = ld[92] - l[90] * ld[56] - l[91] * ld[57];
    l[92] = ld[92] * id[22];
    ld[103] = ld[103] - l[101] * ld[56] - l[102] * ld[57];
    l[103] = ld[103] * id[22];
    ld[115] = ld[115] - l[113] * ld[56] - l[114] * ld[57];
    l[115] = ld[115] * id[22];
    ld[128] = ld[128] - l[126] * ld[56] - l[127] * ld[57];
    l[128] = ld[128] * id[22];
    ld[142] = ld[142] - l[140] * ld[56] - l[141] * ld[57];
    l[142] = ld[142] * id[22];
    ld[157] = ld[157] - l[155] * ld[56] - l[156] * ld[57];
    l[157] = ld[157] * id[22];
    ld[173] = ld[173] - l[171] * ld[56] - l[172] * ld[57];
    l[173] = ld[173] * id[22];
    ld[190] = ld[190] - l[188] * ld[56] - l[189] * ld[57];
    l[190] = ld[190] * id[22];
    ld[208] = ld[208] - l[206] * ld[56] - l[207] * ld[57];
    l[208] = ld[208] * id[22];
    ld[227] = ld[227] - l[225] * ld[56] - l[226] * ld[57];
    l[227] = ld[227] * id[22];
    ld[247] = ld[247] - l[245] * ld[56] - l[246] * ld[57];
    l[247] = ld[247] * id[22];
    ld[268] = ld[268] - l[266] * ld[56] - l[267] * ld[57];
    l[268] = ld[268] * id[22];
    ld[290] = ld[290] - l[288] * ld[56] - l[289] * ld[57];
    l[290] = ld[290] * id[22];
    ld[313] = ld[313] - l[311] * ld[56] - l[312] * ld[57];
    l[313] = ld[313] * id[22];
    /* column 23 */
    d = a[23] - l[58] * ld[58] - l[59] * ld[59] - l[60] * ld[60] - l[61] * ld[61] - l[62] * ld[62] - l[63] * ld[63]
        - l[64] * ld[64] - l[65] * ld[65];
    id[23] = 1 / d;
    ld[74] = ld[74] - l[66] * ld[58] - l[67] * ld[59] - l[68] * ld[60] - l[69] * ld[61] - l[70] * ld[62]
        - l[71] * ld[63] - l[72] * ld[64] - l[73] * ld[65];
    l[74] = ld[74] * id[23];
    ld[83] = ld[83] - l[80] * ld[63] - l[81] * ld[64] - l[82] * ld[65];
    l[83] = ld[83] * id[23];
    ld[93] = ld[93] - l[90] * ld[63] - l[91] * ld[64] - l[92] * ld[65];
    l[93] = ld[93] * id[23];
    ld[104] = ld[104] - l[101] * ld[63] - l[102] * ld[64] - l[103] * ld[65];
    l[104] = ld[104] * id[23];
    ld[116] = ld[116] - l[113] * ld[63] - l[114] * ld[64] - l[115] * ld[65];
    l[116] = ld[116] * id[23];
    ld[129] = ld[129] - l[126] * ld[63] - l[127] * ld[64] - l[128] * ld[65];
    l[129] = ld[129] * id[23];
    ld[143] = ld[143] - l[140] * ld[63] - l[141] * ld[64] - l[142] * ld[65];
    l[143] = ld[143] * id[23];
    ld[158] = ld[158] - l[155] * ld[63] - l[156] * ld[64] - l[157] * ld[65];
    l[158] = ld[158] * id[23];
    ld[174] = ld[174] - l[171] * ld[63] - l[172] * ld[64] - l[173] * ld[65];
    l[174] = ld[174] * id[23];
    ld[191] = ld[191] - l[188] * ld[63] - l[189] * ld[64] - l[190] * ld[65];
    l[191] = ld[191] * id[23];
    ld[209] = ld[209] - l[206] * ld[63] - l[207] * ld[64] - l[208] * ld[65];
    l[209] = ld[209] * id[23];
    ld[228] = ld[228] - l[225] * ld[63] - l[226] * ld[64] - l[227] * ld[65];
    l[228] = ld[228] * id[23];
    ld[248] = ld[248] - l[245] * ld[63] - l[246] * ld[64] - l[247] * ld[65];
    l[248] = ld[248] * id[23];
    ld[269] = ld[269] - l[266] * ld[63] - l[267] * ld[64] - l[268] * ld[65];
    l[269] = ld[269] * id[23];
    ld[291] = ld[291] - l[288] * ld[63] - l[289] * ld[64] - l[290] * ld[65];
    l[291] = ld[291] * id[23];
    ld[314] = ld[314] - l[311] * ld[63] - l[312] * ld[64] - l[313] * ld[65];
    l[314] = ld[314] * id[23];
    /* column 24 */
    d = a[24] - l[66] * ld[66] - l[67] * ld[67] - l[68] * ld[68] - l[69] * ld[69] - l[70] * ld[70] - l[71] * ld[71]
        - l[72] * ld[72] - l[73] * ld[73] - l[74] * ld[74];
    id[24] = 1 / d;
    ld[84] = ld[84] - l[80] * ld[71] - l[81] * ld[72] - l[82] * ld[73] - l[83] * ld[74];
    l[84] = ld[84] * id[24];
    ld[94] = ld[94] - l[90] * ld[71] - l[91] * ld[72] - l[92] * ld[73] - l[93] * ld[74];
    l[94] = ld[94] * id[24];
    ld[105] = ld[105] - l[101] * ld[71] - l[102] * ld[72] - l[103] * ld[73] - l[104] * ld[74];
    l[105] = ld[105] * id[24];
    ld[117] = ld[117] - l[113] * ld[71] - l[114] * ld[72] - l[115] * ld[73] - l[116] * ld[74];
    l[117] = ld[117] * id[24];
    ld[130] = ld[130] - l[126] * ld[71] - l[127] * ld[72] - l[128] * ld[73] - l[129] * ld[74];
    l[130] = ld[130] * id[24];
    ld[144] = ld[144] - l[140] * ld[71] - l[141] * ld[72] - l[142] * ld[73] - l[143] * ld[74];
    l[144] = ld[144] * id[24];
    ld[159] = ld[159] - l[155] * ld[71] - l[156] * ld[72] - l[157] * ld[73] - l[158] * ld[74];
    l[159] = ld[159] * id[24];
    ld[175] = ld[175] - l[171] * ld[71] - l[172] * ld[72] - l[173] * ld[73] - l[174] * ld[74];
    l[175] = ld[175] * id[24];
    ld[192] = ld[192] - l[188] * ld[71] - l[189] * ld[72] - l[190] * ld[73] - l[191] * ld[74];
    l[192] = ld[192] * id[24];
    ld[210] = ld[210] - l[206] * ld[71] - l[207] * ld[72] - l[208] * ld[73] - l[209] * ld[74];
    l[210] = ld[210] * id[24];
    ld[229] = ld[229] - l[225] * ld[71] - l[226] * ld[72] - l[227] * ld[73] - l[228] * ld[74];
    l[229] = ld[229] * id[24];
    ld[249] = ld[249] - l[245] * ld[71] - l[246] * ld[72] - l[247] * ld[73] - l[248] * ld[74];
    l[249] = ld[249] * id[24];
    ld[270] = ld[270] - l[266] * ld[71] - l[267] * ld[72] - l[268] * ld[73] - l[269] * ld[74];
    l[270] = ld[270] * id[24];
    ld[292] = ld[292] - l[288] * ld[71] - l[289] * ld[72] - l[290] * ld[73] - l[291] * ld[74];
    l[292] = ld[292] * id[24];
    ld[315] = ld[315] - l[311] * ld[71] - l[312] * ld[72] - l[313] * ld[73] - l[314] * ld[74];
    l[315] = ld[315] * id[24];
    /* column 25 */
    d = a[25] - l[75] * ld[75] - l[76] * ld[76] - l[77] * ld[77] - l[78] * ld[78] - l[79] * ld[79] - l[80] * ld[80]
        - l[81] * ld[81] - l[82] * ld[82] - l[83] * ld[83] - l[84] * ld[84];
    id[25] = 1 / d;
    ld[95] = ld[95] - l[85] * ld[75] - l[86] * ld[76] - l[87] * ld[77] - l[88] * ld[78] - l[89] * ld[79]
        - l[90] * ld[80] - l[91] * ld[81] - l[92] * ld[82] - l[93] * ld[83] - l[94] * ld[84];
    l[95] = ld[95] * id[25];
    ld[106] = ld[106] - l[96] * ld[75] - l[97] * ld[76] - l[98] * ld[77] - l[99] * ld[78] - l[100] * ld[79]
        - l[101] * ld[80] - l[102] * ld[81] - l[103] * ld[82] - l[104] * ld[83] - l[105] * ld[84];
    l[106] = ld[106] * id[25];
    ld[118] = ld[118] - l[108] * ld[75] - l[109] * ld[76] - l[110] * ld[77] - l[111] * ld[78] - l[112] * ld[79]
        - l[113] * ld[80] - l[114] * ld[81] - l[115] * ld[82] - l[116] * ld[83] - l[117] * ld[84];
    l[118] = ld[118] * id[25];
    ld[131] = ld[131] - l[121] * ld[75] - l[122] * ld[76] - l[123] * ld[77] - l[124] * ld[78] - l[125] * ld[79]
        - l[126] * ld[80] - l[127] * ld[81] - l[128] * ld[82] - l[129] * ld[83] - l[130] * ld[84];
    l[131] = ld[131] * id[25];
    ld[145] = ld[145] - l[140] * ld[80] - l[141] * ld[81] - l[142] * ld[82] - l[143] * ld[83] - l[144] * ld[84];
    l[145] = ld[145] * id[25];
    ld[160] = ld[160] - l[155] * ld[80] - l[156] * ld[81] - l[157] * ld[82] - l[158] * ld[83] - l[159] * ld[84];
    l[160] = ld[160] * id[25];
    ld[176] = ld[176] - l[171] * ld[80] - l[172] * ld[81] - l[173] * ld[82] - l[174] * ld[83] - l[175] * ld[84];
    l[176] = ld[176] * id[25];
    ld[193] = ld[193] - l[188] * ld[80] - l[189] * ld[81] - l[190] * ld[82] - l[191] * ld[83] - l[192] * ld[84];
    l[193] = ld[193] * id[25];
    ld[211] = ld[211] - l[206] * ld[80] - l[207] * ld[81] - l[208] * ld[82] - l[209] * ld[83] - l[210] * ld[84];
    l[211] = ld[211] * id[25];
    ld[230] = ld[230] - l[225] * ld[80] - l[226] * ld[81] - l[227] * ld[82] - l[228] * ld[83] - l[229] * ld[84];
    l[230] = ld[230] * id[25];
    ld[250] = ld[250] - l[245] * ld[80] - l[246] * ld[81] - l[247] * ld[82] - l[248] * ld[83] - l[249] * ld[84];
    l[250] = ld[250] * id[25];
    ld[271] = ld[271] - l[266] * ld[80] - l[267] * ld[81] - l[268] * ld[82] - l[269] * ld[83] - l[270] * ld[84];
    l[271] = ld[271] * id[25];
    ld[293] = ld[293] - l[288] * ld[80] - l[289] * ld[81] - l[290] * ld[82] - l[291] * ld[83] - l[292] * ld[84];
    l[293] = ld[293] * id[25];
    ld[316] = ld[316] - l[311] * ld[80] - l[312] * ld[81] - l[313] * ld[82] - l[314] * ld[83] - l[315] * ld[84];
    l[316] = ld[316] * id[25];
    /* column 26 */
    d = a[26] - l[85] * ld[85] - l[86] * ld[86] - l[87] * ld[87] - l[88] * ld[88] - l[89] * ld[89] - l[90] * ld[90]
        - l[91] * ld[91] - l[92] * ld[92] - l[93] * ld[93] - l[94] * ld[94] - l[95] * ld[95];
    id[26] = 1 / d;
    ld[107] = ld[107] - l[96] * ld[85] - l[97] * ld[86] - l[98] * ld[87] - l[99] * ld[88] - l[100] * ld[89]
        - l[101] * ld[90] - l[102] * ld[91] - l[103] * ld[92] - l[104] * ld[93] - l[105] * ld[94] - l[106] * ld[95];
    l[107] = ld[107] * id[26];
    ld[119] = ld[119] - l[108] * ld[85] - l[109] * ld[86] - l[110] * ld[87] - l[111] * ld[88] - l[112] * ld[89]
        - l[113] * ld[90] - l[114] * ld[91] - l[115] * ld[92] - l[116] * ld[93] - l[117] * ld[94] - l[118] * ld[95];
    l[119] = ld[119] * id[26];
    ld[132] = ld[132] - l[121] * ld[85] - l[122] * ld[86] - l[123] * ld[87] - l[124] * ld[88] - l[125] * ld[89]
        - l[126] * ld[90] - l[127] * ld[91] - l[128] * ld[92] - l[129] * ld[93] - l[130] * ld[94] - l[131] * ld[95];
    l[132] = ld[132] * id[26];
    ld[146] = ld[146] - l[140] * ld[90] - l[141] * ld[91] - l[142] * ld[92] - l[143] * ld[93] - l[144] * ld[94]
        - l[145] * ld[95];
    l[146] = ld[146] * id[26];
    ld[161] = ld[161] - l[155] * ld[90] - l[156] * ld[91] - l[157] * ld[92] - l[158] * ld[93] - l[159] * ld[94]
        - l[160] * ld[95];
    l[161] = ld[161] * id[26];
    ld[177] = ld[177] - l[171] * ld[90] - l[172] * ld[91] - l[173] * ld[92] - l[174] * ld[93] - l[175] * ld[94]
        - l[176] * ld[95];
    l[177] = ld[177] * id[26];
    ld[194] = ld[194] - l[188] * ld[90] - l[189] * ld[91] - l[190] * ld[92] - l[191] * ld[93] - l[192] * ld[94]
        - l[193] * ld[95];
    l[194] = ld[194] * id[26];
    ld[212] = ld[212] - l[206] * ld[90] - l[207] * ld[91] - l[208] * ld[92] - l[209] * ld[93] - l[210] * ld[94]
        - l[211] * ld[95];
    l[212] = ld[212] * id[26];
    ld[231] = ld[231] - l[225] * ld[90] - l[226] * ld[91] - l[227] * ld[92] - l[228] * ld[93] - l[229] * ld[94]
        - l[230] * ld[95];
    l[231] = ld[231] * id[26];
    ld[251] = ld[251] - l[245] * ld[90] - l[246] * ld[91] - l[247] * ld[92] - l[248] * ld[93] - l[249] * ld[94]
        - l[250] * ld[95];
    l[251] = ld[251] * id[26];
    ld[272] = ld[272] - l[266] * ld[90] - l[267] * ld[91] - l[268] * ld[92] - l[269] * ld[93] - l[270] * ld[94]
        - l[271] * ld[95];
    l[272] = ld[272] * id[26];
    ld[294] = ld[294] - l[288] * ld[90] - l[289] * ld[91] - l[290] * ld[92] - l[291] * ld[93] - l[292] * ld[94]
        - l[293] * ld[95];
    l[294] = ld[294] * id[26];
    ld[317] = ld[317] - l[311] * ld[90] - l[312] * ld[91] - l[313] * ld[92] - l[314] * ld[93] - l[315] * ld[94]
        - l[316] * ld[95];
    l[317] = ld[317] * id[26];
    /* column 27 */
    d = a[27] - l[96] * ld[96] - l[97] * ld[97] - l[98] * ld[98] - l[99] * ld[99] - l[100] * ld[100] - l[101] * ld[101]
        - l[102] * ld[102] - l[103] * ld[103] - l[104] * ld[104] - l[105] * ld[105] - l[106] * ld[106]
        - l[107] * ld[107];
    id[27] = 1 / d;
    ld[120] = ld[120] - l[108] * ld[96] - l[109] * ld[97] - l[110] * ld[98] - l[111] * ld[99] - l[112] * ld[100]
        - l[113] * ld[101] - l[114] * ld[102] - l[115] * ld[103] - l[116] * ld[104] - l[117] * ld[105]
        - l[118] * ld[106] - l[119] * ld[107];
    l[120] = ld[120] * id[27];
    ld[133] = ld[133] - l[121] * ld[96] - l[122] * ld[97] - l[123] * ld[98] - l[124] * ld[99] - l[125] * ld[100]
        - l[126] * ld[101] - l[127] * ld[102] - l[128] * ld[103] - l[129] * ld[104] - l[130] * ld[105]
        - l[131] * ld[106] - l[132] * ld[107];
    l[133] = ld[133] * id[27];
    ld[147] = ld[147] - l[140] * ld[101] - l[141] * ld[102] - l[142] * ld[103] - l[143] * ld[104] - l[144] * ld[105]
        - l[145] * ld[106] - l[146] * ld[107];
    l[147] = ld[147] * id[27];
    ld[162] = ld[162] - l[155] * ld[101] - l[156] * ld[102] - l[157] * ld[103] - l[158] * ld[104] - l[159] * ld[105]
        - l[160] * ld[106] - l[161] * ld[107];
    l[162] = ld[162] * id[27];
    ld[178] = ld[178] - l[171] * ld[101] - l[172] * ld[102] - l[173] * ld[103] - l[174] * ld[104] - l[175] * ld[105]
        - l[176] * ld[106] - l[177] * ld[107];
    l[178] = ld[178] * id[27];
    ld[195] = ld[195] - l[188] * ld[101] - l[189] * ld[102] - l[190] * ld[103] - l[191] * ld[104] - l[192] * ld[105]
        - l[193] * ld[106] - l[194] * ld[107];
    l[195] = ld[195] * id[27];
    ld[213] = ld[213] - l[206] * ld[101] - l[207] * ld[102] - l[208] * ld[103] - l[209] * ld[104] - l[210] * ld[105]
        - l[211] * ld[106] - l[212] * ld[107];
    l[213] = ld[213] * id[27];
    ld[232] = ld[232] - l[225] * ld[101] - l[226] * ld[102] - l[227] * ld[103] - l[228] * ld[104] - l[229] * ld[105]
        - l[230] * ld[106] - l[231] * ld[107];
    l[232] = ld[232] * id[27];
    ld[252] = ld[252] - l[245] * ld[101] - l[246] * ld[102] - l[247] * ld[103] - l[248] * ld[104] - l[249] * ld[105]
        - l[250] * ld[106] - l[251] * ld[107];
    l[252] = ld[252] * id[27];
    ld[273] = ld[273] - l[266] * ld[101] - l[267] * ld[102] - l[268] * ld[103] - l[269] * ld[104] - l[270] * ld[105]
        - l[271] * ld[106] - l[272] * ld[107];
    l[273] = ld[273] * id[27];
    ld[295] = ld[295] - l[288] * ld[101] - l[289] * ld[102] - l[290] * ld[103] - l[291] * ld[104] - l[292] * ld[105]
        - l[293] * ld[106] - l[294] * ld[107];
    l[295] = ld[295] * id[27];
    ld[318] = ld[318] - l[311] * ld[101] - l[312] * ld[102] - l[313] * ld[103] - l[314] * ld[104] - l[315] * ld[105]
        - l[316] * ld[106] - l[317] * ld[107];
    l[318] = ld[318] * id[27];
    /* column 28 */
    d = a[28] - l[108] * ld[108] - l[109] * ld[109] - l[110] * ld[110] - l[111] * ld[111] - l[112] * ld[112]
        - l[113] * ld[113] - l[114] * ld[114] - l[115] * ld[115] - l[116] * ld[116] - l[117] * ld[117]
        - l[118] * ld[118] - l[119] * ld[119] - l[120] * ld[120];
    id[28] = 1 / d;
    ld[134] = ld[134] - l[121] * ld[108] - l[122] * ld[109] - l[123] * ld[110] - l[124] * ld[111] - l[125] * ld[112]
        - l[126] * ld[113] - l[127] * ld[114] - l[128] * ld[115] - l[129] * ld[116] - l[130] * ld[117]
        - l[131] * ld[118] - l[132] * ld[119] - l[133] * ld[120];
    l[134] = ld[134] * id[28];
    ld[148] = ld[148] - l[140] * ld[113] - l[141] * ld[114] - l[142] * ld[115] - l[143] * ld[116] - l[144] * ld[117]
        - l[145] * ld[118] - l[146] * ld[119] - l[147] * ld[120];
    l[148] = ld[148] * id[28];
    ld[163] = ld[163] - l[155] * ld[113] - l[156] * ld[114] - l[157] * ld[115] - l[158] * ld[116] - l[159] * ld[117]
        - l[160] * ld[118] - l[161] * ld[119] - l[162] * ld[120];
    l[163] = ld[163] * id[28];
    ld[179] = ld[179] - l[171] * ld[113] - l[172] * ld[114] - l[173] * ld[115] - l[174] * ld[116] - l[175] * ld[117]
        - l[176] * ld[118] - l[177] * ld[119] - l[178] * ld[120];
    l[179] = ld[179] * id[28];
    ld[196] = ld[196] - l[188] * ld[113] - l[189] * ld[114] - l[190] * ld[115] - l[191] * ld[116] - l[192] * ld[117]
        - l[193] * ld[118] - l[194] * ld[119] - l[195] * ld[120];
    l[196] = ld[196] * id[28];
    ld[214] = ld[214] - l[206] * ld[113] - l[207] * ld[114] - l[208] * ld[115] - l[209] * ld[116] - l[210] * ld[117]
        - l[211] * ld[118] - l[212] * ld[119] - l[213] * ld[120];
    l[214] = ld[214] * id[28];
    ld[233] = ld[233] - l[225] * ld[113] - l[226] * ld[114] - l[227] * ld[115] - l[228] * ld[116] - l[229] * ld[117]
        - l[230] * ld[118] - l[231] * ld[119] - l[232] * ld[120];
    l[233] = ld[233] * id[28];
    ld[253] = ld[253] - l[245] * ld[113] - l[246] * ld[114] - l[247] * ld[115] - l[248] * ld[116] - l[249] * ld[117]
        - l[250] * ld[118] - l[251] * ld[119] - l[252] * ld[120];
    l[253] = ld[253] * id[28];
    ld[274] = ld[274] - l[266] * ld[113] - l[267] * ld[114] - l[268] * ld[115] - l[269] * ld[116] - l[270] * ld[117]
        - l[271] * ld[118] - l[272] * ld[119] - l[273] * ld[120];
    l[274] = ld[274] * id[28];
    ld[296] = ld[296] - l[288] * ld[113] - l[289] * ld[114] - l[290] * ld[115] - l[291] * ld[116] - l[292] * ld[117]
        - l[293] * ld[118] - l[294] * ld[119] - l[295] * ld[120];
    l[296] = ld[296] * id[28];
    ld[319] = ld[319] - l[311] * ld[113] - l[312] * ld[114] - l[313] * ld[115] - l[314] * ld[116] - l[315] * ld[117]
        - l[316] * ld[118] - l[317] * ld[119] - l[318] * ld[120];
    l[319] = ld[319] * id[28];
    /* column 29 */
    d = a[29] - l[121] * ld[121] - l[122] * ld[122] - l[123] * ld[123] - l[124] * ld[124] - l[125] * ld[125]
        - l[126] * ld[126] - l[127] * ld[127] - l[128] * ld[128] - l[129] * ld[129] - l[130] * ld[130]
        - l[131] * ld[131] - l[132] * ld[132] - l[133] * ld[133] - l[134] * ld[134];
    id[29] = 1 / d;
    ld[149] = ld[149] - l[140] * ld[126] - l[141] * ld[127] - l[142] * ld[128] - l[143] * ld[129] - l[144] * ld[130]
        - l[145] * ld[131] - l[146] * ld[132] - l[147] * ld[133] - l[148] * ld[134];
    l[149] = ld[149] * id[29];
    ld[164] = ld[164] - l[155] * ld[126] - l[156] * ld[127] - l[157] * ld[128] - l[158] * ld[129] - l[159] * ld[130]
        - l[160] * ld[131] - l[161] * ld[132] - l[162] * ld[133] - l[163] * ld[134];
    l[164] = ld[164] * id[29];
    ld[180] = ld[180] - l[171] * ld[126] - l[172] * ld[127] - l[173] * ld[128] - l[174] * ld[129] - l[175] * ld[130]
        - l[176] * ld[131] - l[177] * ld[132] - l[178] * ld[133] - l[179] * ld[134];
    l[180] = ld[180] * id[29];
    ld[197] = ld[197] - l[188] * ld[126] - l[189] * ld[127] - l[190] * ld[128] - l[191] * ld[129] - l[192] * ld[130]
        - l[193] * ld[131] - l[194] * ld[132] - l[195] * ld[133] - l[196] * ld[134];
    l[197] = ld[197] * id[29];
    ld[215] = ld[215] - l[206] * ld[126] - l[207] * ld[127] - l[208] * ld[128] - l[209] * ld[129] - l[210] * ld[130]
        - l[211] * ld[131] - l[212] * ld[132] - l[213] * ld[133] - l[214] * ld[134];
    l[215] = ld[215] * id[29];
    ld[234] = ld[234] - l[225] * ld[126] - l[226] * ld[127] - l[227] * ld[128] - l[228] * ld[129] - l[229] * ld[130]
        - l[230] * ld[131] - l[231] * ld[132] - l[232] * ld[133] - l[233] * ld[134];
    l[234] = ld[234] * id[29];
    ld[254] = ld[254] - l[245] * ld[126] - l[246] * ld[127] - l[247] * ld[128] - l[248] * ld[129] - l[249] * ld[130]
        - l[250] * ld[131] - l[251] * ld[132] - l[252] * ld[133] - l[253] * ld[134];
    l[254] = ld[254] * id[29];
    ld[275] = ld[275] - l[266] * ld[126] - l[267] * ld[127] - l[268] * ld[128] - l[269] * ld[129] - l[270] * ld[130]
        - l[271] * ld[131] - l[272] * ld[132] - l[273] * ld[133] - l[274] * ld[134];
    l[275] = ld[275] * id[29];
    ld[297] = ld[297] - l[288] * ld[126] - l[289] * ld[127] - l[290] * ld[128] - l[291] * ld[129] - l[292] * ld[130]
        - l[293] * ld[131] - l[294] * ld[132] - l[295] * ld[133] - l[296] * ld[134];
    l[297] = ld[297] * id[29];
    ld[320] = ld[320] - l[311] * ld[126] - l[312] * ld[127] - l[313] * ld[128] - l[314] * ld[129] - l[315] * ld[130]
        - l[316] * ld[131] - l[317] * ld[132] - l[318] * ld[133] - l[319] * ld[134];
    l[320] = ld[320] * id[29];
    /* column 30 */
    d = a[30] - l[135] * ld[135] - l[136] * ld[136] - l[137] * ld[137] - l[138] * ld[138] - l[139] * ld[139]
        - l[140] * ld[140] - l[141] * ld[141] - l[142] * ld[142] - l[143] * ld[143] - l[144] * ld[144]
        - l[145] * ld[145] - l[146] * ld[146] - l[147] * ld[147] - l[148] * ld[148] - l[149] * ld[149];
    id[30] = 1 / d;
    ld[165] = ld[165] - l[150] * ld[135] - l[151] * ld[136] - l[152] * ld[137] - l[153] * ld[138] - l[154] * ld[139]
        - l[155] * ld[140] - l[156] * ld[141] - l[157] * ld[142] - l[158] * ld[143] - l[159] * ld[144]
        - l[160] * ld[145] - l[161] * ld[146] - l[162] * ld[147] - l[163] * ld[148] - l[164] * ld[149];
    l[165] = ld[165] * id[30];
    ld[181] = ld[181] - l[166] * ld[135] - l[167] * ld[136] - l[168] * ld[137] - l[169] * ld[138] - l[170] * ld[139]
        - l[171] * ld[140] - l[172] * ld[141] - l[173] * ld[142] - l[174] * ld[143] - l[175] * ld[144]
        - l[176] * ld[145] - l[177] * ld[146] - l[178] * ld[147] - l[179] * ld[148] - l[180] * ld[149];
    l[181] = ld[181] * id[30];
    ld[198] = ld[198] - l[183] * ld[135] - l[184] * ld[136] - l[185] * ld[137] - l[186] * ld[138] - l[187] * ld[139]
        - l[188] * ld[140] - l[189] * ld[141] - l[190] * ld[142] - l[191] * ld[143] - l[192] * ld[144]
        - l[193] * ld[145] - l[194] * ld[146] - l[195] * ld[147] - l[196] * ld[148] - l[197] * ld[149];
    l[198] = ld[198] * id[30];
    ld[216] = ld[216] - l[201] * ld[135] - l[202] * ld[136] - l[203] * ld[137] - l[204] * ld[138] - l[205] * ld[139]
        - l[206] * ld[140] - l[207] * ld[141] - l[208] * ld[142] - l[209] * ld[143] - l[210] * ld[144]
        - l[211] * ld[145] - l[212] * ld[146] - l[213] * ld[147] - l[214] * ld[148] - l[215] * ld[149];
    l[216] = ld[216] * id[30];
    ld[235] = ld[235] - l[225] * ld[140] - l[226] * ld[141] - l[227] * ld[142] - l[228] * ld[143] - l[229] * ld[144]
        - l[230] * ld[145] - l[231] * ld[146] - l[232] * ld[147] - l[233] * ld[148] - l[234] * ld[149];
    l[235] = ld[235] * id[30];
    ld[255] = ld[255] - l[245] * ld[140] - l[246] * ld[141] - l[247] * ld[142] - l[248] * ld[143] - l[249] * ld[144]
        - l[250] * ld[145] - l[251] * ld[146] - l[252] * ld[147] - l[253] * ld[148] - l[254] * ld[149];
    l[255] = ld[255] * id[30];
    ld[276] = ld[276] - l[266] * ld[140] - l[267] * ld[141] - l[268] * ld[142] - l[269] * ld[143] - l[270] * ld[144]
        - l[271] * ld[145] - l[272] * ld[146] - l[273] * ld[147] - l[274] * ld[148] - l[275] * ld[149];
    l[276] = ld[276] * id[30];
    ld[298] = ld[298] - l[288] * ld[140] - l[289] * ld[141] - l[290] * ld[142] - l[291] * ld[143] - l[292] * ld[144]
        - l[293] * ld[145] - l[294] * ld[146] - l[295] * ld[147] - l[296] * ld[148] - l[297] * ld[149];
    l[298] = ld[298] * id[30];
    ld[321] = ld[321] - l[311] * ld[140] - l[312] * ld[141] - l[313] * ld[142] - l[314] * ld[143] - l[315] * ld[144]
        - l[316] * ld[145] - l[317] * ld[146] - l[318] * ld[147] - l[319] * ld[148] - l[320] * ld[149];
    l[321] = ld[321] * id[30];
    /* column 31 */
    d = a[31] - l[150] * ld[150] - l[151] * ld[151] - l[152] * ld[152] - l[153] * ld[153] - l[154] * ld[154]
        - l[155] * ld[155] - l[156] * ld[156] - l[157] * ld[157] - l[158] * ld[158] - l[159] * ld[159]
        - l[160] * ld[160] - l[161] * ld[161] - l[162] * ld[162] - l[163] * ld[163] - l[164] * ld[164]
        - l[165] * ld[165];
    id[31] = 1 / d;
    ld[182] = ld[182] - l[166] * ld[150] - l[167] * ld[151] - l[168] * ld[152] - l[169] * ld[153] - l[170] * ld[154]
        - l[171] * ld[155] - l[172] * ld[156] - l[173] * ld[157] - l[174] * ld[158] - l[175] * ld[159]
        - l[176] * ld[160] - l[177] * ld[161] - l[178] * ld[162] - l[179] * ld[163] - l[180] * ld[164]
        - l[181] * ld[165];
    l[182] = ld[182] * id[31];
    ld[199] = ld[199] - l[183] * ld[150] - l[184] * ld[151] - l[185] * ld[152] - l[186] * ld[153] - l[187] * ld[154]
        - l[188] * ld[155] - l[189] * ld[156] - l[190] * ld[157] - l[191] * ld[158] - l[192] * ld[159]
        - l[193] * ld[160] - l[194] * ld[161] - l[195] * ld[162] - l[196] * ld[163] - l[197] * ld[164]
        - l[198] * ld[165];
    l[199] = ld[199] * id[31];
    ld[217] = ld[217] - l[201] * ld[150] - l[202] * ld[151] - l[203] * ld[152] - l[204] * ld[153] - l[205] * ld[154]
        - l[206] * ld[155] - l[207] * ld[156] - l[208] * ld[157] - l[209] * ld[158] - l[210] * ld[159]
        - l[211] * ld[160] - l[212] * ld[161] - l[213] * ld[162] - l[214] * ld[163] - l[215] * ld[164]
        - l[216] * ld[165];
    l[217] = ld[217] * id[31];
    ld[236] = ld[236] - l[225] * ld[155] - l[226] * ld[156] - l[227] * ld[157] - l[228] * ld[158] - l[229] * ld[159]
        - l[230] * ld[160] - l[231] * ld[161] - l[232] * ld[162] - l[233] * ld[163] - l[234] * ld[164]
        - l[235] * ld[165];
    l[236] = ld[236] * id[31];
    ld[256] = ld[256] - l[245] * ld[155] - l[246] * ld[156] - l[247] * ld[157] - l[248] * ld[158] - l[249] * ld[159]
        - l[250] * ld[160] - l[251] * ld[161] - l[252] * ld[162] - l[253] * ld[163] - l[254] * ld[164]
        - l[255] * ld[165];
    l[256] = ld[256] * id[31];
    ld[277] = ld[277] - l[266] * ld[155] - l[267] * ld[156] - l[268] * ld[157] - l[269] * ld[158] - l[270] * ld[159]
        - l[271] * ld[160] - l[272] * ld[161] - l[273] * ld[162] - l[274] * ld[163] - l[275] * ld[164]
        - l[276] * ld[165];
    l[277] = ld[277] * id[31];
    ld[299] = ld[299] - l[288] * ld[155] - l[289] * ld[156] - l[290] * ld[157] - l[291] * ld[158] - l[292] * ld[159]
        - l[293] * ld[160] - l[294] * ld[161] - l[295] * ld[162] - l[296] * ld[163] - l[297] * ld[164]
        - l[298] * ld[165];
    l[299] = ld[299] * id[31];
    ld[322] = ld[322] - l[311] * ld[155] - l[312] * ld[156] - l[313] * ld[157] - l[314] * ld[158] - l[315] * ld[159]
        - l[316] * ld[160] - l[317] * ld[161] - l[318] * ld[162] - l[319] * ld[163] - l[320] * ld[164]
        - l[321] * ld[165];
    l[322] = ld[322] * id[31];
    /* column 32 */
    d = a[32] - l[166] * ld[166] - l[167] * ld[167] - l[168] * ld[168] - l[169] * ld[169] - l[170] * ld[170]
        - l[171] * ld[171] - l[172] * ld[172] - l[173] * ld[173] - l[174] * ld[174] - l[175] * ld[175]
        - l[176] * ld[176] - l[177] * ld[177] - l[178] * ld[178] - l[179] * ld[179] - l[180] * ld[180]
        - l[181] * ld[181] - l[182] * ld[182];
    id[32] = 1 / d;
    ld[200] = ld[200] - l[183] * ld[166] - l[184] * ld[167] - l[185] * ld[168] - l[186] * ld[169] - l[187] * ld[170]
        - l[188] * ld[171] - l[189] * ld[172] - l[190] * ld[173] - l[191] * ld[174] - l[192] * ld[175]
        - l[193] * ld[176] - l[194] * ld[177] - l[195] * ld[178] - l[196] * ld[179] - l[197] * ld[180]
        - l[198] * ld[181] - l[199] * ld[182];
    l[200] = ld[200] * id[32];
    ld[218] = ld[218] - l[201] * ld[166] - l[202] * ld[167] - l[203] * ld[168] - l[204] * ld[169] - l[205] * ld[170]
        - l[206] * ld[171] - l[207] * ld[172] - l[208] * ld[173] - l[209] * ld[174] - l[210] * ld[175]
        - l[211] * ld[176] - l[212] * ld[177] - l[213] * ld[178] - l[214] * ld[179] - l[215] * ld[180]
        - l[216] * ld[181] - l[217] * ld[182];
    l[218] = ld[218] * id[32];
    ld[237] = ld[237] - l[225] * ld[171] - l[226] * ld[172] - l[227] * ld[173] - l[228] * ld[174] - l[229] * ld[175]
        - l[230] * ld[176] - l[231] * ld[177] - l[232] * ld[178] - l[233] * ld[179] - l[234] * ld[180]
        - l[235] * ld[181] - l[236] * ld[182];
    l[237] = ld[237] * id[32];
    ld[257] = ld[257] - l[245] * ld[171] - l[246] * ld[172] - l[247] * ld[173] - l[248] * ld[174] - l[249] * ld[175]
        - l[250] * ld[176] - l[251] * ld[177] - l[252] * ld[178] - l[253] * ld[179] - l[254] * ld[180]
        - l[255] * ld[181] - l[256] * ld[182];
    l[257] = ld[257] * id[32];
    ld[278] = ld[278] - l[266] * ld[171] - l[267] * ld[172] - l[268] * ld[173] - l[269] * ld[174] - l[270] * ld[175]
        - l[271] * ld[176] - l[272] * ld[177] - l[273] * ld[178] - l[274] * ld[179] - l[275] * ld[180]
        - l[276] * ld[181] - l[277] * ld[182];
    l[278] = ld[278] * id[32];
    ld[300] = ld[300] - l[288] * ld[171] - l[289] * ld[172] - l[290] * ld[173] - l[291] * ld[174] - l[292] * ld[175]
        - l[293] * ld[176] - l[294] * ld[177] - l[295] * ld[178] - l[296] * ld[179] - l[297] * ld[180]
        - l[298] * ld[181] - l[299] * ld[182];
    l[300] = ld[300] * id[32];
    ld[323] = ld[323] - l[311] * ld[171] - l[312] * ld[172] - l[313] * ld[173] - l[314] * ld[174] - l[315] * ld[175]
        - l[316] * ld[176] - l[317] * ld[177] - l[318] * ld[178] - l[319] * ld[179] - l[320] * ld[180]
        - l[321] * ld[181] - l[322] * ld[182];
    l[323] = ld[323] * id[32];
    /* column 33 */
    d = a[33] - l[183] * ld[183] - l[184] * ld[184] - l[185] * ld[185] - l[186] * ld[186] - l[187] * ld[187]
        - l[188] * ld[188] - l[189] * ld[189] - l[190] * ld[190] - l[191] * ld[191] - l[192] * ld[192]
        - l[193] * ld[193] - l[194] * ld[194] - l[195] * ld[195] - l[196] * ld[196] - l[197] * ld[197]
        - l[198] * ld[198] - l[199] * ld[199] - l[200] * ld[200];
    id[33] = 1 / d;
    ld[219] = ld[219] - l[201] * ld[183] - l[202] * ld[184] - l[203] * ld[185] - l[204] * ld[186] - l[205] * ld[187]
        - l[206] * ld[188] - l[207] * ld[189] - l[208] * ld[190] - l[209] * ld[191] - l[210] * ld[192]
        - l[211] * ld[193] - l[212] * ld[194] - l[213] * ld[195] - l[214] * ld[196] - l[215] * ld[197]
        - l[216] * ld[198] - l[217] * ld[199] - l[218] * ld[200];
    l[219] = ld[219] * id[33];
    ld[238] = ld[238] - l[225] * ld[188] - l[226] * ld[189] - l[227] * ld[190] - l[228] * ld[191] - l[229] * ld[192]
        - l[230] * ld[193] - l[231] * ld[194] - l[232] * ld[195] - l[233] * ld[196] - l[234] * ld[197]
        - l[235] * ld[198] - l[236] * ld[199] - l[237] * ld[200];
    l[238] = ld[238] * id[33];
    ld[258] = ld[258] - l[245] * ld[188] - l[246] * ld[189] - l[247] * ld[190] - l[248] * ld[191] - l[249] * ld[192]
        - l[250] * ld[193] - l[251] * ld[194] - l[252] * ld[195] - l[253] * ld[196] - l[254] * ld[197]
        - l[255] * ld[198] - l[256] * ld[199] - l[257] * ld[200];
    l[258] = ld[258] * id[33];
    ld[279] = ld[279] - l[266] * ld[188] - l[267] * ld[189] - l[268] * ld[190] - l[269] * ld[191] - l[270] * ld[192]
        - l[271] * ld[193] - l[272] * ld[194] - l[273] * ld[195] - l[274] * ld[196] - l[275] * ld[197]
        - l[276] * ld[198] - l[277] * ld[199] - l[278] * ld[200];
    l[279] = ld[279] * id[33];
    ld[301] = ld[301] - l[288] * ld[188] - l[289] * ld[189] - l[290] * ld[190] - l[291] * ld[191] - l[292] * ld[192]
        - l[293] * ld[193] - l[294] * ld[194] - l[295] * ld[195] - l[296] * ld[196] - l[297] * ld[197]
        - l[298] * ld[198] - l[299] * ld[199] - l[300] * ld[200];
    l[301] = ld[301] * id[33];
    ld[324] = ld[324] - l[311] * ld[188] - l[312] * ld[189] - l[313] * ld[190] - l[314] * ld[191] - l[315] * ld[192]
        - l[316] * ld[193] - l[317] * ld[194] - l[318] * ld[195] - l[319] * ld[196] - l[320] * ld[197]
        - l[321] * ld[198] - l[322] * ld[199] - l[323] * ld[200];
    l[324] = ld[324] * id[33];
    /* column 34 */
    d = a[34] - l[201] * ld[201] - l[202] * ld[202] - l[203] * ld[203] - l[204] * ld[204] - l[205] * ld[205]
        - l[206] * ld[206] - l[207] * ld[207] - l[208] * ld[208] - l[209] * ld[209] - l[210] * ld[210]
        - l[211] * ld[211] - l[212] * ld[212] - l[213] * ld[213] - l[214] * ld[214] - l[215] * ld[215]
        - l[216] * ld[216] - l[217] * ld[217] - l[218] * ld[218] - l[219] * ld[219];
    id[34] = 1 / d;
    ld[239] = ld[239] - l[225] * ld[206] - l[226] * ld[207] - l[227] * ld[208] - l[228] * ld[209] - l[229] * ld[210]
        - l[230] * ld[211] - l[231] * ld[212] - l[232] * ld[213] - l[233] * ld[214] - l[234] * ld[215]
        - l[235] * ld[216] - l[236] * ld[217] - l[237] * ld[218] - l[238] * ld[219];
    l[239] = ld[239] * id[34];
    ld[259] = ld[259] - l[245] * ld[206] - l[246] * ld[207] - l[247] * ld[208] - l[248] * ld[209] - l[249] * ld[210]
        - l[250] * ld[211] - l[251] * ld[212] - l[252] * ld[213] - l[253] * ld[214] - l[254] * ld[215]
        - l[255] * ld[216] - l[256] * ld[217] - l[257] * ld[218] - l[258] * ld[219];
    l[259] = ld[259] * id[34];
    ld[280] = ld[280] - l[266] * ld[206] - l[267] * ld[207] - l[268] * ld[208] - l[269] * ld[209] - l[270] * ld[210]
        - l[271] * ld[211] - l[272] * ld[212] - l[273] * ld[213] - l[274] * ld[214] - l[275] * ld[215]
        - l[276] * ld[216] - l[277] * ld[217] - l[278] * ld[218] - l[279] * ld[219];
    l[280] = ld[280] * id[34];
    ld[302] = ld[302] - l[288] * ld[206] - l[289] * ld[207] - l[290] * ld[208] - l[291] * ld[209] - l[292] * ld[210]
        - l[293] * ld[211] - l[294] * ld[212] - l[295] * ld[213] - l[296] * ld[214] - l[297] * ld[215]
        - l[298] * ld[216] - l[299] * ld[217] - l[300] * ld[218] - l[301] * ld[219];
    l[302] = ld[302] * id[34];
    ld[325] = ld[325] - l[311] * ld[206] - l[312] * ld[207] - l[313] * ld[208] - l[314] * ld[209] - l[315] * ld[210]
        - l[316] * ld[211] - l[317] * ld[212] - l[318] * ld[213] - l[319] * ld[214] - l[320] * ld[215]
        - l[321] * ld[216] - l[322] * ld[217] - l[323] * ld[218] - l[324] * ld[219];
    l[325] = ld[325] * id[34];
    /* column 35 */
    d = a[35] - l[220] * ld[220] - l[221] * ld[221] - l[222] * ld[222] - l[223] * ld[223] - l[224] * ld[224]
        - l[225] * ld[225] - l[226] * ld[226] - l[227] * ld[227] - l[228] * ld[228] - l[229] * ld[229]
        - l[230] * ld[230] - l[231] * ld[231] - l[232] * ld[232] - l[233] * ld[233] - l[234] * ld[234]
        - l[235] * ld[235] - l[236] * ld[236] - l[237] * ld[237] - l[238] * ld[238] - l[239] * ld[239];
    id[35] = 1 / d;
    ld[260] = ld[260] - l[240] * ld[220] - l[241] * ld[221] - l[242] * ld[222] - l[243] * ld[223] - l[244] * ld[224]
        - l[245] * ld[225] - l[246] * ld[226] - l[247] * ld[227] - l[248] * ld[228] - l[249] * ld[229]
        - l[250] * ld[230] - l[251] * ld[231] - l[252] * ld[232] - l[253] * ld[233] - l[254] * ld[234]
        - l[255] * ld[235] - l[256] * ld[236] - l[257] * ld[237] - l[258] * ld[238] - l[259] * ld[239];
    l[260] = ld[260] * id[35];
    ld[281] = ld[281] - l[261] * ld[220] - l[262] * ld[221] - l[263] * ld[222] - l[264] * ld[223] - l[265] * ld[224]
        - l[266] * ld[225] - l[267] * ld[226] - l[268] * ld[227] - l[269] * ld[228] - l[270] * ld[229]
        - l[271] * ld[230] - l[272] * ld[231] - l[273] * ld[232] - l[274] * ld[233] - l[275] * ld[234]
        - l[276] * ld[235] - l[277] * ld[236] - l[278] * ld[237] - l[279] * ld[238] - l[280] * ld[239];
    l[281] = ld[281] * id[35];
    ld[303] = ld[303] - l[283] * ld[220] - l[284] * ld[221] - l[285] * ld[222] - l[286] * ld[223] - l[287] * ld[224]
        - l[288] * ld[225] - l[289] * ld[226] - l[290] * ld[227] - l[291] * ld[228] - l[292] * ld[229]
        - l[293] * ld[230] - l[294] * ld[231] - l[295] * ld[232] - l[296] * ld[233] - l[297] * ld[234]
        - l[298] * ld[235] - l[299] * ld[236] - l[300] * ld[237] - l[301] * ld[238] - l[302] * ld[239];
    l[303] = ld[303] * id[35];
    ld[326] = ld[326] - l[306] * ld[220] - l[307] * ld[221] - l[308] * ld[222] - l[309] * ld[223] - l[310] * ld[224]
        - l[311] * ld[225] - l[312] * ld[226] - l[313] * ld[227] - l[314] * ld[228] - l[315] * ld[229]
        - l[316] * ld[230] - l[317] * ld[231] - l[318] * ld[232] - l[319] * ld[233] - l[320] * ld[234]
        - l[321] * ld[235] - l[322] * ld[236] - l[323] * ld[237] - l[324] * ld[238] - l[325] * ld[239];
    l[326] = ld[326] * id[35];
    /* column 36 */
    d = a[36] - l[240] * ld[240] - l[241] * ld[241] - l[242] * ld[242] - l[243] * ld[243] - l[244] * ld[244]
        - l[245] * ld[245] - l[246] * ld[246] - l[247] * ld[247] - l[248] * ld[248] - l[249] * ld[249]
        - l[250] * ld[250] - l[251] * ld[251] - l[252] * ld[252] - l[253] * ld[253] - l[254] * ld[254]
        - l[255] * ld[255] - l[256] * ld[256] - l[257] * ld[257] - l[258] * ld[258] - l[259] * ld[259]
        - l[260] * ld[260];
    id[36] = 1 / d;
    ld[282] = ld[282] - l[261] * ld[240] - l[262] * ld[241] - l[263] * ld[242] - l[264] * ld[243] - l[265] * ld[244]
        - l[266] * ld[245] - l[267] * ld[246] - l[268] * ld[247] - l[269] * ld[248] - l[270] * ld[249]
        - l[271] * ld[250] - l[272] * ld[251] - l[273] * ld[252] - l[274] * ld[253] - l[275] * ld[254]
        - l[276] * ld[255] - l[277] * ld[256] - l[278] * ld[257] - l[279] * ld[258] - l[280] * ld[259]
        - l[281] * ld[260];
    l[282] = ld[282] * id[36];
    ld[304] = ld[304] - l[283] * ld[240] - l[284] * ld[241] - l[285] * ld[242] - l[286] * ld[243] - l[287] * ld[244]
        - l[288] * ld[245] - l[289] * ld[246] - l[290] * ld[247] - l[291] * ld[248] - l[292] * ld[249]
        - l[293] * ld[250] - l[294] * ld[251] - l[295] * ld[252] - l[296] * ld[253] - l[297] * ld[254]
        - l[298] * ld[255] - l[299] * ld[256] - l[300] * ld[257] - l[301] * ld[258] - l[302] * ld[259]
        - l[303] * ld[260];
    l[304] = ld[304] * id[36];
    ld[327] = ld[327] - l[306] * ld[240] - l[307] * ld[241] - l[308] * ld[242] - l[309] * ld[243] - l[310] * ld[244]
        - l[311] * ld[245] - l[312] * ld[246] - l[313] * ld[247] - l[314] * ld[248] - l[315] * ld[249]
        - l[316] * ld[250] - l[317] * ld[251] - l[318] * ld[252] - l[319] * ld[253] - l[320] * ld[254]
        - l[321] * ld[255] - l[322] * ld[256] - l[323] * ld[257] - l[324] * ld[258] - l[325] * ld[259]
        - l[326] * ld[260];
    l[327] = ld[327] * id[36];
    /* column 37 */
    d = a[37] - l[261] * ld[261] - l[262] * ld[262] - l[263] * ld[263] - l[264] * ld[264] - l[265] * ld[265]
        - l[266] * ld[266] - l[267] * ld[267] - l[268] * ld[268] - l[269] * ld[269] - l[270] * ld[270]
        - l[271] * ld[271] - l[272] * ld[272] - l[273] * ld[273] - l[274] * ld[274] - l[275] * ld[275]
        - l[276] * ld[276] - l[277] * ld[277] - l[278] * ld[278] - l[279] * ld[279] - l[280] * ld[280]
        - l[281] * ld[281] - l[282] * ld[282];
    id[37] = 1 / d;
    ld[305] = ld[305] - l[283] * ld[261] - l[284] * ld[262] - l[285] * ld[263] - l[286] * ld[264] - l[287] * ld[265]
        - l[288] * ld[266] - l[289] * ld[267] - l[290] * ld[268] - l[291] * ld[269] - l[292] * ld[270]
        - l[293] * ld[271] - l[294] * ld[272] - l[295] * ld[273] - l[296] * ld[274] - l[297] * ld[275]
        - l[298] * ld[276] - l[299] * ld[277] - l[300] * ld[278] - l[301] * ld[279] - l[302] * ld[280]
        - l[303] * ld[281] - l[304] * ld[282];
    l[305] = ld[305] * id[37];
    ld[328] = ld[328] - l[306] * ld[261] - l[307] * ld[262] - l[308] * ld[263] - l[309] * ld[264] - l[310] * ld[265]
        - l[311] * ld[266] - l[312] * ld[267] - l[313] * ld[268] - l[314] * ld[269] - l[315] * ld[270]
        - l[316] * ld[271] - l[317] * ld[272] - l[318] * ld[273] - l[319] * ld[274] - l[320] * ld[275]
        - l[321] * ld[276] - l[322] * ld[277] - l[323] * ld[278] - l[324] * ld[279] - l[325] * ld[280]
        - l[326] * ld[281] - l[327] * ld[282];
    l[328] = ld[328] * id[37];
    /* column 38 */
    d = a[38] - l[283] * ld[283] - l[284] * ld[284] - l[285] * ld[285] - l[286] * ld[286] - l[287] * ld[287]
        - l[288] * ld[288] - l[289] * ld[289] - l[290] * ld[290] - l[291] * ld[291] - l[292] * ld[292]
        - l[293] * ld[293] - l[294] * ld[294] - l[295] * ld[295] - l[296] * ld[296] - l[297] * ld[297]
        - l[298] * ld[298] - l[299] * ld[299] - l[300] * ld[300] - l[301] * ld[301] - l[302] * ld[302]
        - l[303] * ld[303] - l[304] * ld[304] - l[305] * ld[305];
    id[38] = 1 / d;
    ld[329] = ld[329] - l[306] * ld[283] - l[307] * ld[284] - l[308] * ld[285] - l[309] * ld[286] - l[310] * ld[287]
        - l[311] * ld[288] - l[312] * ld[289] - l[313] * ld[290] - l[314] * ld[291] - l[315] * ld[292]
        - l[316] * ld[293] - l[317] * ld[294] - l[318] * ld[295] - l[319] * ld[296] - l[320] * ld[297]
        - l[321] * ld[298] - l[322] * ld[299] - l[323] * ld[300] - l[324] * ld[301] - l[325] * ld[302]
        - l[326] * ld[303] - l[327] * ld[304] - l[328] * ld[305];
    l[329] = ld[329] * id[38];
    /* column 39 */
    d = a[39] - l[306] * ld[306] - l[307] * ld[307] - l[308] * ld[308] - l[309] * ld[309] - l[310] * ld[310]
        - l[311] * ld[311] - l[312] * ld[312] - l[313] * ld[313] - l[314] * ld[314] - l[315] * ld[315]
        - l[316] * ld[316] - l[317] * ld[317] - l[318] * ld[318] - l[319] * ld[319] - l[320] * ld[320]
        - l[321] * ld[321] - l[322] * ld[322] - l[323] * ld[323] - l[324] * ld[324] - l[325] * ld[325]
        - l[326] * ld[326] - l[327] * ld[327] - l[328] * ld[328] - l[329] * ld[329];
    id[39] = 1 / d;
    /* L y = b */
    y[0] = b[0];
    y[1] = b[1] - l[0] * y[0];
    y[2] = b[2] - l[1] * y[0] - l[2] * y[1];
    y[3] = b[3];
    y[4] = b[4] - l[3] * y[3];
    y[5] = b[5] - l[4] * y[3] - l[5] * y[4];
    y[6] = b[6] - l[6] * y[0] - l[7] * y[1] - l[8] * y[2];
    y[7] = b[7] - l[9] * y[0] - l[10] * y[1] - l[11] * y[2] - l[12] * y[6];
    y[8] = b[8] - l[13] * y[3] - l[14] * y[4] - l[15] * y[5];
    y[9] = b[9] - l[16] * y[3] - l[17] * y[4] - l[18] * y[5] - l[19] * y[8];
    y[10] = b[10];
    y[11] = b[11] - l[20] * y[10];
    y[12] = b[12] - l[21] * y[10] - l[22] * y[11];
    y[13] = b[13];
    y[14] = b[14] - l[23] * y[13];
    y[15] = b[15] - l[24] * y[13] - l[25] * y[14];
    y[16] = b[16] - l[26] * y[10] - l[27] * y[11] - l[28] * y[12];
    y[17] = b[17] - l[29] * y[10] - l[30] * y[11] - l[31] * y[12] - l[32] * y[16];
    y[18] = b[18] - l[33] * y[13] - l[34] * y[14] - l[35] * y[15];
    y[19] = b[19] - l[36] * y[13] - l[37] * y[14] - l[38] * y[15] - l[39] * y[18];
    y[20] = b[20] - l[40] * y[0] - l[41] * y[1] - l[42] * y[2] - l[43] * y[6] - l[44] * y[7];
    y[21] = b[21] - l[45] * y[0] - l[46] * y[1] - l[47] * y[2] - l[48] * y[6] - l[49] * y[7] - l[50] * y[20];
    y[22] = b[22] - l[51] * y[0] - l[52] * y[1] - l[53] * y[2] - l[54] * y[6] - l[55] * y[7] - l[56] * y[20]
        - l[57] * y[21];
    y[23] = b[23] - l[58] * y[0] - l[59] * y[1] - l[60] * y[2] - l[61] * y[6] - l[62] * y[7] - l[63] * y[20]
        - l[64] * y[21] - l[65] * y[22];
    y[24] = b[24] - l[66] * y[0] - l[67] * y[1] - l[68] * y[2] - l[69] * y[6] - l[70] * y[7] - l[71] * y[20]
        - l[72] * y[21] - l[73] * y[22] - l[74] * y[23];
    y[25] = b[25] - l[75] * y[3] - l[76] * y[4] - l[77] * y[5] - l[78] * y[8] - l[79] * y[9] - l[80] * y[20]
        - l[81] * y[21] - l[82] * y[22] - l[83] * y[23] - l[84] * y[24];
    y[26] = b[26] - l[85] * y[3] - l[86] * y[4] - l[87] * y[5] - l[88] * y[8] - l[89] * y[9] - l[90] * y[20]
        - l[91] * y[21] - l[92] * y[22] - l[93] * y[23] - l[94] * y[24] - l[95] * y[25];
    y[27] = b[27] - l[96] * y[3] - l[97] * y[4] - l[98] * y[5] - l[99] * y[8] - l[100] * y[9] - l[101] * y[20]
        - l[102] * y[21] - l[103] * y[22] - l[104] * y[23] - l[105] * y[24] - l[106] * y[25] - l[107] * y[26];
    y[28] = b[28] - l[108] * y[3] - l[109] * y[4] - l[110] * y[5] - l[111] * y[8] - l[112] * y[9] - l[113] * y[20]
        - l[114] * y[21] - l[115] * y[22] - l[116] * y[23] - l[117] * y[24] - l[118] * y[25] - l[119] * y[26]
        - l[120] * y[27];
    y[29] = b[29] - l[121] * y[3] - l[122] * y[4] - l[123] * y[5] - l[124] * y[8] - l[125] * y[9] - l[126] * y[20]
        - l[127] * y[21] - l[128] * y[22] - l[129] * y[23] - l[130] * y[24] - l[131] * y[25] - l[132] * y[26]
        - l[133] * y[27] - l[134] * y[28];
    y[30] = b[30] - l[135] * y[10] - l[136] * y[11] - l[137] * y[12] - l[138] * y[16] - l[139] * y[17] - l[140] * y[20]
        - l[141] * y[21] - l[142] * y[22] - l[143] * y[23] - l[144] * y[24] - l[145] * y[25] - l[146] * y[26]
        - l[147] * y[27] - l[148] * y[28] - l[149] * y[29];
    y[31] = b[31] - l[150] * y[10] - l[151] * y[11] - l[152] * y[12] - l[153] * y[16] - l[154] * y[17] - l[155] * y[20]
        - l[156] * y[21] - l[157] * y[22] - l[158] * y[23] - l[159] * y[24] - l[160] * y[25] - l[161] * y[26]
        - l[162] * y[27] - l[163] * y[28] - l[164] * y[29] - l[165] * y[30];
    y[32] = b[32] - l[166] * y[10] - l[167] * y[11] - l[168] * y[12] - l[169] * y[16] - l[170] * y[17] - l[171] * y[20]
        - l[172] * y[21] - l[173] * y[22] - l[174] * y[23] - l[175] * y[24] - l[176] * y[25] - l[177] * y[26]
        - l[178] * y[27] - l[179] * y[28] - l[180] * y[29] - l[181] * y[30] - l[182] * y[31];
    y[33] = b[33] - l[183] * y[10] - l[184] * y[11] - l[185] * y[12] - l[186] * y[16] - l[187] * y[17] - l[188] * y[20]
        - l[189] * y[21] - l[190] * y[22] - l[191] * y[23] - l[192] * y[24] - l[193] * y[25] - l[194] * y[26]
        - l[195] * y[27] - l[196] * y[28] - l[197] * y[29] - l[198] * y[30] - l[199] * y[31] - l[200] * y[32];
    y[34] = b[34] - l[201] * y[10] - l[202] * y[11] - l[203] * y[12] - l[204] * y[16] - l[205] * y[17] - l[206] * y[20]
        - l[207] * y[21] - l[208] * y[22] - l[209] * y[23] - l[210] * y[24] - l[211] * y[25] - l[212] * y[26]
        - l[213] * y[27] - l[214] * y[28] - l[215] * y[29] - l[216] * y[30] - l[217] * y[31] - l[218] * y[32]
        - l[219] * y[33];
    y[35] = b[35] - l[220] * y[13] - l[221] * y[14] - l[222] * y[15] - l[223] * y[18] - l[224] * y[19] - l[225] * y[20]
        - l[226] * y[21] - l[227] * y[22] - l[228] * y[23] - l[229] * y[24] - l[230] * y[25] - l[231] * y[26]
        - l[232] * y[27] - l[233] * y[28] - l[234] * y[29] - l[235] * y[30] - l[236] * y[31] - l[237] * y[32]
        - l[238] * y[33] - l[239] * y[34];
    y[36] = b[36] - l[240] * y[13] - l[241] * y[14] - l[242] * y[15] - l[243] * y[18] - l[244] * y[19] - l[245] * y[20]
        - l[246] * y[21] - l[247] * y[22] - l[248] * y[23] - l[249] * y[24] - l[250] * y[25] - l[251] * y[26]
        - l[252] * y[27] - l[253] * y[28] - l[254] * y[29] - l[255] * y[30] - l[256] * y[31] - l[257] * y[32]
        - l[258] * y[33] - l[259] * y[34] - l[260] * y[35];
    y[37] = b[37] - l[261] * y[13] - l[262] * y[14] - l[263] * y[15] - l[264] * y[18] - l[265] * y[19] - l[266] * y[20]
        - l[267] * y[21] - l[268] * y[22] - l[269] * y[23] - l[270] * y[24] - l[271] * y[25] - l[272] * y[26]
        - l[273] * y[27] - l[274] * y[28] - l[275] * y[29] - l[276] * y[30] - l[277] * y[31] - l[278] * y[32]
        - l[279] * y[33] - l[280] * y[34] - l[281] * y[35] - l[282] * y[36];
    y[38] = b[38] - l[283] * y[13] - l[284] * y[14] - l[285] * y[15] - l[286] * y[18] - l[287] * y[19] - l[288] * y[20]
        - l[289] * y[21] - l[290] * y[22] - l[291] * y[23] - l[292] * y[24] - l[293] * y[25] - l[294] * y[26]
        - l[295] * y[27] - l[296] * y[28] - l[297] * y[29] - l[298] * y[30] - l[299] * y[31] - l[300] * y[32]
        - l[301] * y[33] - l[302] * y[34] - l[303] * y[35] - l[304] * y[36] - l[305] * y[37];
    y[39] = b[39] - l[306] * y[13] - l[307] * y[14] - l[308] * y[15] - l[309] * y[18] - l[310] * y[19] - l[311] * y[20]
        - l[312] * y[21] - l[313] * y[22] - l[314] * y[23] - l[315] * y[24] - l[316] * y[25] - l[317] * y[26]
        - l[318] * y[27] - l[319] * y[28] - l[320] * y[29] - l[321] * y[30] - l[322] * y[31] - l[323] * y[32]
        - l[324] * y[33] - l[325] * y[34] - l[326] * y[35] - l[327] * y[36] - l[328] * y[37] - l[329] * y[38];
    /* y / D */
    y[0] *= id[0];
    y[1] *= id[1];
    y[2] *= id[2];
    y[3] *= id[3];
    y[4] *= id[4];
    y[5] *= id[5];
    y[6] *= id[6];
    y[7] *= id[7];
    y[8] *= id[8];
    y[9] *= id[9];
    y[10] *= id[10];
    y[11] *= id[11];
    y[12] *= id[12];
    y[13] *= id[13];
    y[14] *= id[14];
    y[15] *= id[15];
    y[16] *= id[16];
    y[17] *= id[17];
    y[18] *= id[18];
    y[19] *= id[19];
    y[20] *= id[20];
    y[21] *= id[21];
    y[22] *= id[22];
    y[23] *= id[23];
    y[24] *= id[24];
    y[25] *= id[25];
    y[26] *= id[26];
    y[27] *= id[27];
    y[28] *= id[28];
    y[29] *= id[29];
    y[30] *= id[30];
    y[31] *= id[31];
    y[32] *= id[32];
    y[33] *= id[33];
    y[34] *= id[34];
    y[35] *= id[35];
    y[36] *= id[36];
    y[37] *= id[37];
    y[38] *= id[38];
    y[39] *= id[39];
    /* L^T lambda = y / D, from the last row up */
    y[38] = y[38] - l[329] * y[39];
    y[37] = y[37] - l[305] * y[38] - l[328] * y[39];
    y[36] = y[36] - l[282] * y[37] - l[304] * y[38] - l[327] * y[39];
    y[35] = y[35] - l[260] * y[36] - l[281] * y[37] - l[303] * y[38] - l[326] * y[39];
    y[34] = y[34] - l[239] * y[35] - l[259] * y[36] - l[280] * y[37] - l[302] * y[38] - l[325] * y[39];
    y[33] = y[33] - l[219] * y[34] - l[238] * y[35] - l[258] * y[36] - l[279] * y[37] - l[301] * y[38] - l[324] * y[39];
    y[32] = y[32] - l[200] * y[33] - l[218] * y[34] - l[237] * y[35] - l[257] * y[36] - l[278] * y[37] - l[300] * y[38]
        - l[323] * y[39];
    y[31] = y[31] - l[182] * y[32] - l[199] * y[33] - l[217] * y[34] - l[236] * y[35] - l[256] * y[36] - l[277] * y[37]
        - l[299] * y[38] - l[322] * y[39];
    y[30] = y[30] - l[165] * y[31] - l[181] * y[32] - l[198] * y[33] - l[216] * y[34] - l[235] * y[35] - l[255] * y[36]
        - l[276] * y[37] - l[298] * y[38] - l[321] * y[39];
    y[29] = y[29] - l[149] * y[30] - l[164] * y[31] - l[180] * y[32] - l[197] * y[33] - l[215] * y[34] - l[234] * y[35]
        - l[254] * y[36] - l[275] * y[37] - l[297] * y[38] - l[320] * y[39];
    y[28] = y[28] - l[134] * y[29] - l[148] * y[30] - l[163] * y[31] - l[179] * y[32] - l[196] * y[33] - l[214] * y[34]
        - l[233] * y[35] - l[253] * y[36] - l[274] * y[37] - l[296] * y[38] - l[319] * y[39];
    y[27] = y[27] - l[120] * y[28] - l[133] * y[29] - l[147] * y[30] - l[162] * y[31] - l[178] * y[32] - l[195] * y[33]
        - l[213] * y[34] - l[232] * y[35] - l[252] * y[36] - l[273] * y[37] - l[295] * y[38] - l[318] * y[39];
    y[26] = y[26] - l[107] * y[27] - l[119] * y[28] - l[132] * y[29] - l[146] * y[30] - l[161] * y[31] - l[177] * y[32]
        - l[194] * y[33] - l[212] * y[34] - l[231] * y[35] - l[251] * y[36] - l[272] * y[37] - l[294] * y[38]
        - l[317] * y[39];
    y[25] = y[25] - l[95] * y[26] - l[106] * y[27] - l[118] * y[28] - l[131] * y[29] - l[145] * y[30] - l[160] * y[31]
        - l[176] * y[32] - l[193] * y[33] - l[211] * y[34] - l[230] * y[35] - l[250] * y[36] - l[271] * y[37]
        - l[293] * y[38] - l[316] * y[39];
    y[24] = y[24] - l[84] * y[25] - l[94] * y[26] - l[105] * y[27] - l[117] * y[28] - l[130] * y[29] - l[144] * y[30]
        - l[159] * y[31] - l[175] * y[32] - l[192] * y[33] - l[210] * y[34] - l[229] * y[35] - l[249] * y[36]
        - l[270] * y[37] - l[292] * y[38] - l[315] * y[39];
    y[23] = y[23] - l[74] * y[24] - l[83] * y[25] - l[93] * y[26] - l[104] * y[27] - l[116] * y[28] - l[129] * y[29]
        - l[143] * y[30] - l[158] * y[31] - l[174] * y[32] - l[191] * y[33] - l[209] * y[34] - l[228] * y[35]
        - l[248] * y[36] - l[269] * y[37] - l[291] * y[38] - l[314] * y[39];
    y[22] = y[22] - l[65] * y[23] - l[73] * y[24] - l[82] * y[25] - l[92] * y[26] - l[103] * y[27] - l[115] * y[28]
        - l[128] * y[29] - l[142] * y[30] - l[157] * y[31] - l[173] * y[32] - l[190] * y[33] - l[208] * y[34]
        - l[227] * y[35] - l[247] * y[36] - l[268] * y[37] - l[290] * y[38] - l[313] * y[39];
    y[21] = y[21] - l[57] * y[22] - l[64] * y[23] - l[72] * y[24] - l[81] * y[25] - l[91] * y[26] - l[102] * y[27]
        - l[114] * y[28] - l[127] * y[29] - l[141] * y[30] - l[156] * y[31] - l[172] * y[32] - l[189] * y[33]
        - l[207] * y[34] - l[226] * y[35] - l[246] * y[36] - l[267] * y[37] - l[289] * y[38] - l[312] * y[39];
    y[20] = y[20] - l[50] * y[21] - l[56] * y[22] - l[63] * y[23] - l[71] * y[24] - l[80] * y[25] - l[90] * y[26]
        - l[101] * y[27] - l[113] * y[28] - l[126] * y[29] - l[140] * y[30] - l[155] * y[31] - l[171] * y[32]
        - l[188] * y[33] - l[206] * y[34] - l[225] * y[35] - l[245] * y[36] - l[266] * y[37] - l[288] * y[38]
        - l[311] * y[39];
    y[19] = y[19] - l[224] * y[35] - l[244] * y[36] - l[265] * y[37] - l[287] * y[38] - l[310] * y[39];
    y[18] = y[18] - l[39] * y[19] - l[223] * y[35] - l[243] * y[36] - l[264] * y[37] - l[286] * y[38] - l[309] * y[39];
    y[17] = y[17] - l[139] * y[30] - l[154] * y[31] - l[170] * y[32] - l[187] * y[33] - l[205] * y[34];
    y[16] = y[16] - l[32] * y[17] - l[138] * y[30] - l[153] * y[31] - l[169] * y[32] - l[186] * y[33] - l[204] * y[34];
    y[15] = y[15] - l[35] * y[18] - l[38] * y[19] - l[222] * y[35] - l[242] * y[36] - l[263] * y[37] - l[285] * y[38]
        - l[308] * y[39];
    y[14] = y[14] - l[25] * y[15] - l[34] * y[18] - l[37] * y[19] - l[221] * y[35] - l[241] * y[36] - l[262] * y[37]
        - l[284] * y[38] - l[307] * y[39];
    y[13] = y[13] - l[23] * y[14] - l[24] * y[15] - l[33] * y[18] - l[36] * y[19] - l[220] * y[35] - l[240] * y[36]
        - l[261] * y[37] - l[283] * y[38] - l[306] * y[39];
    y[12] = y[12] - l[28] * y[16] - l[31] * y[17] - l[137] * y[30] - l[152] * y[31] - l[168] * y[32] - l[185] * y[33]
        - l[203] * y[34];
    y[11] = y[11] - l[22] * y[12] - l[27] * y[16] - l[30] * y[17] - l[136] * y[30] - l[151] * y[31] - l[167] * y[32]
        - l[184] * y[33] - l[202] * y[34];
    y[10] = y[10] - l[20] * y[11] - l[21] * y[12] - l[26] * y[16] - l[29] * y[17] - l[135] * y[30] - l[150] * y[31]
        - l[166] * y[32] - l[183] * y[33] - l[201] * y[34];
    y[9] = y[9] - l[79] * y[25] - l[89] * y[26] - l[100] * y[27] - l[112] * y[28] - l[125] * y[29];
    y[8] = y[8] - l[19] * y[9] - l[78] * y[25] - l[88] * y[26] - l[99] * y[27] - l[111] * y[28] - l[124] * y[29];
    y[7] = y[7] - l[44] * y[20] - l[49] * y[21] - l[55] * y[22] - l[62] * y[23] - l[70] * y[24];
    y[6] = y[6] - l[12] * y[7] - l[43] * y[20] - l[48] * y[21] - l[54] * y[22] - l[61] * y[23] - l[69] * y[24];
    y[5] = y[5] - l[15] * y[8] - l[18] * y[9] - l[77] * y[25] - l[87] * y[26] - l[98] * y[27] - l[110] * y[28]
        - l[123] * y[29];
    y[4] = y[4] - l[5] * y[5] - l[14] * y[8] - l[17] * y[9] - l[76] * y[25] - l[86] * y[26] - l[97] * y[27]
        - l[109] * y[28] - l[122] * y[29];
    y[3] = y[3] - l[3] * y[4] - l[4] * y[5] - l[13] * y[8] - l[16] * y[9] - l[75] * y[25] - l[85] * y[26]
        - l[96] * y[27] - l[108] * y[28] - l[121] * y[29];
    y[2] = y[2] - l[8] * y[6] - l[11] * y[7] - l[42] * y[20] - l[47] * y[21] - l[53] * y[22] - l[60] * y[23]
        - l[68] * y[24];
    y[1] = y[1] - l[2] * y[2] - l[7] * y[6] - l[10] * y[7] - l[41] * y[20] - l[46] * y[21] - l[52] * y[22]
        - l[59] * y[23] - l[67] * y[24];
    y[0] = y[0] - l[0] * y[1] - l[1] * y[2] - l[6] * y[6] - l[9] * y[7] - l[40] * y[20] - l[45] * y[21] - l[51] * y[22]
        - l[58] * y[23] - l[66] * y[24];
}

/* Pattern 1, first met with Panoz/EspGTS/MendezRacing/GTS_10.veh: 34 rows, 246 entries of L below the diagonal, 256
   + 124 assembly pairs. A live rear axle: 0 the car's body; 1, 2 the front wheel carriers, each held to the body by
   five bars, 3, 4 their wheels; 5 the rear axle, held to the body by four bars, 6, 7 its wheels; each wheel on its
   carrier or the axle by a ball joint and a hinge. */
static const unsigned short pattern1_pairs[380][3] = {
    {40, 40, 20}, {42, 40, 119}, {42, 42, 21}, {44, 40, 130}, {44, 42, 131}, {44, 44, 22}, {46, 40, 142}, {46, 42, 143},
    {46, 44, 144}, {46, 46, 23}, {48, 40, 150}, {48, 42, 151}, {48, 44, 152}, {48, 46, 153}, {48, 48, 24},
    {50, 40, 159}, {50, 42, 160}, {50, 44, 161}, {50, 46, 162}, {50, 48, 163}, {50, 50, 25}, {52, 40, 169},
    {52, 42, 170}, {52, 44, 171}, {52, 46, 172}, {52, 48, 173}, {52, 50, 174}, {52, 52, 26}, {54, 40, 180},
    {54, 42, 181}, {54, 44, 182}, {54, 46, 183}, {54, 48, 184}, {54, 50, 185}, {54, 52, 186}, {54, 54, 27},
    {56, 40, 192}, {56, 42, 193}, {56, 44, 194}, {56, 46, 195}, {56, 48, 196}, {56, 50, 197}, {56, 52, 198},
    {56, 54, 199}, {56, 56, 28}, {58, 40, 205}, {58, 42, 206}, {58, 44, 207}, {58, 46, 208}, {58, 48, 209},
    {58, 50, 210}, {58, 52, 211}, {58, 54, 212}, {58, 56, 213}, {58, 58, 29}, {60, 40, 219}, {60, 42, 220},
    {60, 44, 221}, {60, 46, 222}, {60, 48, 223}, {60, 50, 224}, {60, 52, 225}, {60, 54, 226}, {60, 56, 227},
    {60, 58, 228}, {60, 60, 30}, {62, 40, 234}, {62, 42, 235}, {62, 44, 236}, {62, 46, 237}, {62, 48, 238},
    {62, 50, 239}, {62, 52, 240}, {62, 54, 241}, {62, 56, 242}, {62, 58, 243}, {62, 60, 244}, {62, 62, 31},
    {64, 40, 250}, {64, 42, 251}, {64, 44, 252}, {64, 46, 253}, {64, 48, 254}, {64, 50, 255}, {64, 52, 256},
    {64, 54, 257}, {64, 56, 258}, {64, 58, 259}, {64, 60, 260}, {64, 62, 261}, {64, 64, 32}, {66, 40, 267},
    {66, 42, 268}, {66, 44, 269}, {66, 46, 270}, {66, 48, 271}, {66, 50, 272}, {66, 52, 273}, {66, 54, 274},
    {66, 56, 275}, {66, 58, 276}, {66, 60, 277}, {66, 62, 278}, {66, 64, 279}, {66, 66, 33}, {21, 21, 10}, {23, 21, 79},
    {23, 23, 11}, {25, 21, 80}, {25, 23, 81}, {25, 25, 12}, {49, 21, 145}, {49, 23, 146}, {49, 25, 147}, {49, 49, 24},
    {51, 21, 154}, {51, 23, 155}, {51, 25, 156}, {51, 49, 163}, {51, 51, 25}, {53, 21, 164}, {53, 23, 165},
    {53, 25, 166}, {53, 49, 173}, {53, 51, 174}, {53, 53, 26}, {55, 21, 175}, {55, 23, 176}, {55, 25, 177},
    {55, 49, 184}, {55, 51, 185}, {55, 53, 186}, {55, 55, 27}, {57, 21, 187}, {57, 23, 188}, {57, 25, 189},
    {57, 49, 196}, {57, 51, 197}, {57, 53, 198}, {57, 55, 199}, {57, 57, 28}, {31, 31, 15}, {33, 31, 89}, {33, 33, 16},
    {35, 31, 90}, {35, 33, 91}, {35, 35, 17}, {59, 31, 200}, {59, 33, 201}, {59, 35, 202}, {59, 59, 29}, {61, 31, 214},
    {61, 33, 215}, {61, 35, 216}, {61, 59, 228}, {61, 61, 30}, {63, 31, 229}, {63, 33, 230}, {63, 35, 231},
    {63, 59, 243}, {63, 61, 244}, {63, 63, 31}, {65, 31, 245}, {65, 33, 246}, {65, 35, 247}, {65, 59, 259},
    {65, 61, 260}, {65, 63, 261}, {65, 65, 32}, {67, 31, 262}, {67, 33, 263}, {67, 35, 264}, {67, 59, 276},
    {67, 61, 277}, {67, 63, 278}, {67, 65, 279}, {67, 67, 33}, {20, 20, 10}, {22, 20, 79}, {22, 22, 11}, {24, 20, 80},
    {24, 22, 81}, {24, 24, 12}, {30, 30, 15}, {32, 30, 89}, {32, 32, 16}, {34, 30, 90}, {34, 32, 91}, {34, 34, 17},
    {1, 1, 0}, {3, 1, 34}, {3, 3, 1}, {5, 1, 35}, {5, 3, 36}, {5, 5, 2}, {7, 1, 37}, {7, 3, 38}, {7, 5, 39}, {7, 7, 3},
    {9, 1, 40}, {9, 3, 41}, {9, 5, 42}, {9, 7, 43}, {9, 9, 4}, {11, 1, 44}, {11, 3, 45}, {11, 5, 46}, {11, 7, 47},
    {11, 9, 48}, {11, 11, 5}, {41, 1, 99}, {41, 3, 100}, {41, 5, 101}, {41, 7, 102}, {41, 9, 103}, {41, 11, 104},
    {41, 41, 20}, {43, 1, 109}, {43, 3, 110}, {43, 5, 111}, {43, 7, 112}, {43, 9, 113}, {43, 11, 114}, {43, 41, 119},
    {43, 43, 21}, {45, 1, 120}, {45, 3, 121}, {45, 5, 122}, {45, 7, 123}, {45, 9, 124}, {45, 11, 125}, {45, 41, 130},
    {45, 43, 131}, {45, 45, 22}, {47, 1, 132}, {47, 3, 133}, {47, 5, 134}, {47, 7, 135}, {47, 9, 136}, {47, 11, 137},
    {47, 41, 142}, {47, 43, 143}, {47, 45, 144}, {47, 47, 23}, {0, 0, 0}, {2, 0, 34}, {2, 2, 1}, {4, 0, 35}, {4, 2, 36},
    {4, 4, 2}, {6, 6, 3}, {8, 6, 43}, {8, 8, 4}, {10, 6, 47}, {10, 8, 48}, {10, 10, 5}, {27, 21, 82}, {27, 23, 83},
    {27, 25, 84}, {27, 27, 13}, {29, 21, 85}, {29, 23, 86}, {29, 25, 87}, {29, 27, 88}, {29, 29, 14}, {49, 27, 148},
    {49, 29, 149}, {51, 27, 157}, {51, 29, 158}, {53, 27, 167}, {53, 29, 168}, {55, 27, 178}, {55, 29, 179},
    {57, 27, 190}, {57, 29, 191}, {37, 31, 92}, {37, 33, 93}, {37, 35, 94}, {37, 37, 18}, {39, 31, 95}, {39, 33, 96},
    {39, 35, 97}, {39, 37, 98}, {39, 39, 19}, {59, 37, 203}, {59, 39, 204}, {61, 37, 217}, {61, 39, 218}, {63, 37, 232},
    {63, 39, 233}, {65, 37, 248}, {65, 39, 249}, {67, 37, 265}, {67, 39, 266}, {26, 20, 82}, {26, 22, 83}, {26, 24, 84},
    {26, 26, 13}, {28, 20, 85}, {28, 22, 86}, {28, 24, 87}, {28, 26, 88}, {28, 28, 14}, {36, 30, 92}, {36, 32, 93},
    {36, 34, 94}, {36, 36, 18}, {38, 30, 95}, {38, 32, 96}, {38, 34, 97}, {38, 36, 98}, {38, 38, 19}, {13, 1, 49},
    {13, 3, 50}, {13, 5, 51}, {13, 7, 52}, {13, 9, 53}, {13, 11, 54}, {13, 13, 6}, {15, 1, 55}, {15, 3, 56},
    {15, 5, 57}, {15, 7, 58}, {15, 9, 59}, {15, 11, 60}, {15, 13, 61}, {15, 15, 7}, {17, 1, 62}, {17, 3, 63},
    {17, 5, 64}, {17, 7, 65}, {17, 9, 66}, {17, 11, 67}, {17, 13, 68}, {17, 15, 69}, {17, 17, 8}, {19, 1, 70},
    {19, 3, 71}, {19, 5, 72}, {19, 7, 73}, {19, 9, 74}, {19, 11, 75}, {19, 13, 76}, {19, 15, 77}, {19, 17, 78},
    {19, 19, 9}, {41, 13, 105}, {41, 15, 106}, {41, 17, 107}, {41, 19, 108}, {43, 13, 115}, {43, 15, 116},
    {43, 17, 117}, {43, 19, 118}, {45, 13, 126}, {45, 15, 127}, {45, 17, 128}, {45, 19, 129}, {47, 13, 138},
    {47, 15, 139}, {47, 17, 140}, {47, 19, 141}, {12, 0, 49}, {12, 2, 50}, {12, 4, 51}, {12, 12, 6}, {14, 0, 55},
    {14, 2, 56}, {14, 4, 57}, {14, 12, 61}, {14, 14, 7}, {16, 6, 65}, {16, 8, 66}, {16, 10, 67}, {16, 16, 8},
    {18, 6, 73}, {18, 8, 74}, {18, 10, 75}, {18, 16, 78}, {18, 18, 9}
};

/* Pattern 1's A = J M^-1 J^T: a[0..34) the diagonal, a[34..280) the entries below it; each pair of slots on one
   body adds its product, in the pairs' order. */
static void pattern1_assemble(MbSys *s) {
    mbreal *a = s->a;
    memset(a, 0, sizeof(mbreal) * 280);
    /* body 0 */
    a[20] += pair_product(s, 40, 40);
    a[119] += pair_product(s, 42, 40);
    a[21] += pair_product(s, 42, 42);
    a[130] += pair_product(s, 44, 40);
    a[131] += pair_product(s, 44, 42);
    a[22] += pair_product(s, 44, 44);
    a[142] += pair_product(s, 46, 40);
    a[143] += pair_product(s, 46, 42);
    a[144] += pair_product(s, 46, 44);
    a[23] += pair_product(s, 46, 46);
    a[150] += pair_product(s, 48, 40);
    a[151] += pair_product(s, 48, 42);
    a[152] += pair_product(s, 48, 44);
    a[153] += pair_product(s, 48, 46);
    a[24] += pair_product(s, 48, 48);
    a[159] += pair_product(s, 50, 40);
    a[160] += pair_product(s, 50, 42);
    a[161] += pair_product(s, 50, 44);
    a[162] += pair_product(s, 50, 46);
    a[163] += pair_product(s, 50, 48);
    a[25] += pair_product(s, 50, 50);
    a[169] += pair_product(s, 52, 40);
    a[170] += pair_product(s, 52, 42);
    a[171] += pair_product(s, 52, 44);
    a[172] += pair_product(s, 52, 46);
    a[173] += pair_product(s, 52, 48);
    a[174] += pair_product(s, 52, 50);
    a[26] += pair_product(s, 52, 52);
    a[180] += pair_product(s, 54, 40);
    a[181] += pair_product(s, 54, 42);
    a[182] += pair_product(s, 54, 44);
    a[183] += pair_product(s, 54, 46);
    a[184] += pair_product(s, 54, 48);
    a[185] += pair_product(s, 54, 50);
    a[186] += pair_product(s, 54, 52);
    a[27] += pair_product(s, 54, 54);
    a[192] += pair_product(s, 56, 40);
    a[193] += pair_product(s, 56, 42);
    a[194] += pair_product(s, 56, 44);
    a[195] += pair_product(s, 56, 46);
    a[196] += pair_product(s, 56, 48);
    a[197] += pair_product(s, 56, 50);
    a[198] += pair_product(s, 56, 52);
    a[199] += pair_product(s, 56, 54);
    a[28] += pair_product(s, 56, 56);
    a[205] += pair_product(s, 58, 40);
    a[206] += pair_product(s, 58, 42);
    a[207] += pair_product(s, 58, 44);
    a[208] += pair_product(s, 58, 46);
    a[209] += pair_product(s, 58, 48);
    a[210] += pair_product(s, 58, 50);
    a[211] += pair_product(s, 58, 52);
    a[212] += pair_product(s, 58, 54);
    a[213] += pair_product(s, 58, 56);
    a[29] += pair_product(s, 58, 58);
    a[219] += pair_product(s, 60, 40);
    a[220] += pair_product(s, 60, 42);
    a[221] += pair_product(s, 60, 44);
    a[222] += pair_product(s, 60, 46);
    a[223] += pair_product(s, 60, 48);
    a[224] += pair_product(s, 60, 50);
    a[225] += pair_product(s, 60, 52);
    a[226] += pair_product(s, 60, 54);
    a[227] += pair_product(s, 60, 56);
    a[228] += pair_product(s, 60, 58);
    a[30] += pair_product(s, 60, 60);
    a[234] += pair_product(s, 62, 40);
    a[235] += pair_product(s, 62, 42);
    a[236] += pair_product(s, 62, 44);
    a[237] += pair_product(s, 62, 46);
    a[238] += pair_product(s, 62, 48);
    a[239] += pair_product(s, 62, 50);
    a[240] += pair_product(s, 62, 52);
    a[241] += pair_product(s, 62, 54);
    a[242] += pair_product(s, 62, 56);
    a[243] += pair_product(s, 62, 58);
    a[244] += pair_product(s, 62, 60);
    a[31] += pair_product(s, 62, 62);
    a[250] += pair_product(s, 64, 40);
    a[251] += pair_product(s, 64, 42);
    a[252] += pair_product(s, 64, 44);
    a[253] += pair_product(s, 64, 46);
    a[254] += pair_product(s, 64, 48);
    a[255] += pair_product(s, 64, 50);
    a[256] += pair_product(s, 64, 52);
    a[257] += pair_product(s, 64, 54);
    a[258] += pair_product(s, 64, 56);
    a[259] += pair_product(s, 64, 58);
    a[260] += pair_product(s, 64, 60);
    a[261] += pair_product(s, 64, 62);
    a[32] += pair_product(s, 64, 64);
    a[267] += pair_product(s, 66, 40);
    a[268] += pair_product(s, 66, 42);
    a[269] += pair_product(s, 66, 44);
    a[270] += pair_product(s, 66, 46);
    a[271] += pair_product(s, 66, 48);
    a[272] += pair_product(s, 66, 50);
    a[273] += pair_product(s, 66, 52);
    a[274] += pair_product(s, 66, 54);
    a[275] += pair_product(s, 66, 56);
    a[276] += pair_product(s, 66, 58);
    a[277] += pair_product(s, 66, 60);
    a[278] += pair_product(s, 66, 62);
    a[279] += pair_product(s, 66, 64);
    a[33] += pair_product(s, 66, 66);
    /* body 1 */
    a[10] += pair_product(s, 21, 21);
    a[79] += pair_product(s, 23, 21);
    a[11] += pair_product(s, 23, 23);
    a[80] += pair_product(s, 25, 21);
    a[81] += pair_product(s, 25, 23);
    a[12] += pair_product(s, 25, 25);
    a[145] += pair_product(s, 49, 21);
    a[146] += pair_product(s, 49, 23);
    a[147] += pair_product(s, 49, 25);
    a[24] += pair_product(s, 49, 49);
    a[154] += pair_product(s, 51, 21);
    a[155] += pair_product(s, 51, 23);
    a[156] += pair_product(s, 51, 25);
    a[163] += pair_product(s, 51, 49);
    a[25] += pair_product(s, 51, 51);
    a[164] += pair_product(s, 53, 21);
    a[165] += pair_product(s, 53, 23);
    a[166] += pair_product(s, 53, 25);
    a[173] += pair_product(s, 53, 49);
    a[174] += pair_product(s, 53, 51);
    a[26] += pair_product(s, 53, 53);
    a[175] += pair_product(s, 55, 21);
    a[176] += pair_product(s, 55, 23);
    a[177] += pair_product(s, 55, 25);
    a[184] += pair_product(s, 55, 49);
    a[185] += pair_product(s, 55, 51);
    a[186] += pair_product(s, 55, 53);
    a[27] += pair_product(s, 55, 55);
    a[187] += pair_product(s, 57, 21);
    a[188] += pair_product(s, 57, 23);
    a[189] += pair_product(s, 57, 25);
    a[196] += pair_product(s, 57, 49);
    a[197] += pair_product(s, 57, 51);
    a[198] += pair_product(s, 57, 53);
    a[199] += pair_product(s, 57, 55);
    a[28] += pair_product(s, 57, 57);
    /* body 2 */
    a[15] += pair_product(s, 31, 31);
    a[89] += pair_product(s, 33, 31);
    a[16] += pair_product(s, 33, 33);
    a[90] += pair_product(s, 35, 31);
    a[91] += pair_product(s, 35, 33);
    a[17] += pair_product(s, 35, 35);
    a[200] += pair_product(s, 59, 31);
    a[201] += pair_product(s, 59, 33);
    a[202] += pair_product(s, 59, 35);
    a[29] += pair_product(s, 59, 59);
    a[214] += pair_product(s, 61, 31);
    a[215] += pair_product(s, 61, 33);
    a[216] += pair_product(s, 61, 35);
    a[228] += pair_product(s, 61, 59);
    a[30] += pair_product(s, 61, 61);
    a[229] += pair_product(s, 63, 31);
    a[230] += pair_product(s, 63, 33);
    a[231] += pair_product(s, 63, 35);
    a[243] += pair_product(s, 63, 59);
    a[244] += pair_product(s, 63, 61);
    a[31] += pair_product(s, 63, 63);
    a[245] += pair_product(s, 65, 31);
    a[246] += pair_product(s, 65, 33);
    a[247] += pair_product(s, 65, 35);
    a[259] += pair_product(s, 65, 59);
    a[260] += pair_product(s, 65, 61);
    a[261] += pair_product(s, 65, 63);
    a[32] += pair_product(s, 65, 65);
    a[262] += pair_product(s, 67, 31);
    a[263] += pair_product(s, 67, 33);
    a[264] += pair_product(s, 67, 35);
    a[276] += pair_product(s, 67, 59);
    a[277] += pair_product(s, 67, 61);
    a[278] += pair_product(s, 67, 63);
    a[279] += pair_product(s, 67, 65);
    a[33] += pair_product(s, 67, 67);
    /* body 3 */
    a[10] += pair_product(s, 20, 20);
    a[79] += pair_product(s, 22, 20);
    a[11] += pair_product(s, 22, 22);
    a[80] += pair_product(s, 24, 20);
    a[81] += pair_product(s, 24, 22);
    a[12] += pair_product(s, 24, 24);
    /* body 4 */
    a[15] += pair_product(s, 30, 30);
    a[89] += pair_product(s, 32, 30);
    a[16] += pair_product(s, 32, 32);
    a[90] += pair_product(s, 34, 30);
    a[91] += pair_product(s, 34, 32);
    a[17] += pair_product(s, 34, 34);
    /* body 5 */
    a[0] += pair_product(s, 1, 1);
    a[34] += pair_product(s, 3, 1);
    a[1] += pair_product(s, 3, 3);
    a[35] += pair_product(s, 5, 1);
    a[36] += pair_product(s, 5, 3);
    a[2] += pair_product(s, 5, 5);
    a[37] += pair_product(s, 7, 1);
    a[38] += pair_product(s, 7, 3);
    a[39] += pair_product(s, 7, 5);
    a[3] += pair_product(s, 7, 7);
    a[40] += pair_product(s, 9, 1);
    a[41] += pair_product(s, 9, 3);
    a[42] += pair_product(s, 9, 5);
    a[43] += pair_product(s, 9, 7);
    a[4] += pair_product(s, 9, 9);
    a[44] += pair_product(s, 11, 1);
    a[45] += pair_product(s, 11, 3);
    a[46] += pair_product(s, 11, 5);
    a[47] += pair_product(s, 11, 7);
    a[48] += pair_product(s, 11, 9);
    a[5] += pair_product(s, 11, 11);
    a[99] += pair_product(s, 41, 1);
    a[100] += pair_product(s, 41, 3);
    a[101] += pair_product(s, 41, 5);
    a[102] += pair_product(s, 41, 7);
    a[103] += pair_product(s, 41, 9);
    a[104] += pair_product(s, 41, 11);
    a[20] += pair_product(s, 41, 41);
    a[109] += pair_product(s, 43, 1);
    a[110] += pair_product(s, 43, 3);
    a[111] += pair_product(s, 43, 5);
    a[112] += pair_product(s, 43, 7);
    a[113] += pair_product(s, 43, 9);
    a[114] += pair_product(s, 43, 11);
    a[119] += pair_product(s, 43, 41);
    a[21] += pair_product(s, 43, 43);
    a[120] += pair_product(s, 45, 1);
    a[121] += pair_product(s, 45, 3);
    a[122] += pair_product(s, 45, 5);
    a[123] += pair_product(s, 45, 7);
    a[124] += pair_product(s, 45, 9);
    a[125] += pair_product(s, 45, 11);
    a[130] += pair_product(s, 45, 41);
    a[131] += pair_product(s, 45, 43);
    a[22] += pair_product(s, 45, 45);
    a[132] += pair_product(s, 47, 1);
    a[133] += pair_product(s, 47, 3);
    a[134] += pair_product(s, 47, 5);
    a[135] += pair_product(s, 47, 7);
    a[136] += pair_product(s, 47, 9);
    a[137] += pair_product(s, 47, 11);
    a[142] += pair_product(s, 47, 41);
    a[143] += pair_product(s, 47, 43);
    a[144] += pair_product(s, 47, 45);
    a[23] += pair_product(s, 47, 47);
    /* body 6 */
    a[0] += pair_product(s, 0, 0);
    a[34] += pair_product(s, 2, 0);
    a[1] += pair_product(s, 2, 2);
    a[35] += pair_product(s, 4, 0);
    a[36] += pair_product(s, 4, 2);
    a[2] += pair_product(s, 4, 4);
    /* body 7 */
    a[3] += pair_product(s, 6, 6);
    a[43] += pair_product(s, 8, 6);
    a[4] += pair_product(s, 8, 8);
    a[47] += pair_product(s, 10, 6);
    a[48] += pair_product(s, 10, 8);
    a[5] += pair_product(s, 10, 10);
    /* The pairs with a hinge's row, which has no linear part: their angular part only. */
    /* body 1 */
    a[82] += pair_product_angular(s, 27, 21);
    a[83] += pair_product_angular(s, 27, 23);
    a[84] += pair_product_angular(s, 27, 25);
    a[13] += pair_product_angular(s, 27, 27);
    a[85] += pair_product_angular(s, 29, 21);
    a[86] += pair_product_angular(s, 29, 23);
    a[87] += pair_product_angular(s, 29, 25);
    a[88] += pair_product_angular(s, 29, 27);
    a[14] += pair_product_angular(s, 29, 29);
    a[148] += pair_product_angular(s, 49, 27);
    a[149] += pair_product_angular(s, 49, 29);
    a[157] += pair_product_angular(s, 51, 27);
    a[158] += pair_product_angular(s, 51, 29);
    a[167] += pair_product_angular(s, 53, 27);
    a[168] += pair_product_angular(s, 53, 29);
    a[178] += pair_product_angular(s, 55, 27);
    a[179] += pair_product_angular(s, 55, 29);
    a[190] += pair_product_angular(s, 57, 27);
    a[191] += pair_product_angular(s, 57, 29);
    /* body 2 */
    a[92] += pair_product_angular(s, 37, 31);
    a[93] += pair_product_angular(s, 37, 33);
    a[94] += pair_product_angular(s, 37, 35);
    a[18] += pair_product_angular(s, 37, 37);
    a[95] += pair_product_angular(s, 39, 31);
    a[96] += pair_product_angular(s, 39, 33);
    a[97] += pair_product_angular(s, 39, 35);
    a[98] += pair_product_angular(s, 39, 37);
    a[19] += pair_product_angular(s, 39, 39);
    a[203] += pair_product_angular(s, 59, 37);
    a[204] += pair_product_angular(s, 59, 39);
    a[217] += pair_product_angular(s, 61, 37);
    a[218] += pair_product_angular(s, 61, 39);
    a[232] += pair_product_angular(s, 63, 37);
    a[233] += pair_product_angular(s, 63, 39);
    a[248] += pair_product_angular(s, 65, 37);
    a[249] += pair_product_angular(s, 65, 39);
    a[265] += pair_product_angular(s, 67, 37);
    a[266] += pair_product_angular(s, 67, 39);
    /* body 3 */
    a[82] += pair_product_angular(s, 26, 20);
    a[83] += pair_product_angular(s, 26, 22);
    a[84] += pair_product_angular(s, 26, 24);
    a[13] += pair_product_angular(s, 26, 26);
    a[85] += pair_product_angular(s, 28, 20);
    a[86] += pair_product_angular(s, 28, 22);
    a[87] += pair_product_angular(s, 28, 24);
    a[88] += pair_product_angular(s, 28, 26);
    a[14] += pair_product_angular(s, 28, 28);
    /* body 4 */
    a[92] += pair_product_angular(s, 36, 30);
    a[93] += pair_product_angular(s, 36, 32);
    a[94] += pair_product_angular(s, 36, 34);
    a[18] += pair_product_angular(s, 36, 36);
    a[95] += pair_product_angular(s, 38, 30);
    a[96] += pair_product_angular(s, 38, 32);
    a[97] += pair_product_angular(s, 38, 34);
    a[98] += pair_product_angular(s, 38, 36);
    a[19] += pair_product_angular(s, 38, 38);
    /* body 5 */
    a[49] += pair_product_angular(s, 13, 1);
    a[50] += pair_product_angular(s, 13, 3);
    a[51] += pair_product_angular(s, 13, 5);
    a[52] += pair_product_angular(s, 13, 7);
    a[53] += pair_product_angular(s, 13, 9);
    a[54] += pair_product_angular(s, 13, 11);
    a[6] += pair_product_angular(s, 13, 13);
    a[55] += pair_product_angular(s, 15, 1);
    a[56] += pair_product_angular(s, 15, 3);
    a[57] += pair_product_angular(s, 15, 5);
    a[58] += pair_product_angular(s, 15, 7);
    a[59] += pair_product_angular(s, 15, 9);
    a[60] += pair_product_angular(s, 15, 11);
    a[61] += pair_product_angular(s, 15, 13);
    a[7] += pair_product_angular(s, 15, 15);
    a[62] += pair_product_angular(s, 17, 1);
    a[63] += pair_product_angular(s, 17, 3);
    a[64] += pair_product_angular(s, 17, 5);
    a[65] += pair_product_angular(s, 17, 7);
    a[66] += pair_product_angular(s, 17, 9);
    a[67] += pair_product_angular(s, 17, 11);
    a[68] += pair_product_angular(s, 17, 13);
    a[69] += pair_product_angular(s, 17, 15);
    a[8] += pair_product_angular(s, 17, 17);
    a[70] += pair_product_angular(s, 19, 1);
    a[71] += pair_product_angular(s, 19, 3);
    a[72] += pair_product_angular(s, 19, 5);
    a[73] += pair_product_angular(s, 19, 7);
    a[74] += pair_product_angular(s, 19, 9);
    a[75] += pair_product_angular(s, 19, 11);
    a[76] += pair_product_angular(s, 19, 13);
    a[77] += pair_product_angular(s, 19, 15);
    a[78] += pair_product_angular(s, 19, 17);
    a[9] += pair_product_angular(s, 19, 19);
    a[105] += pair_product_angular(s, 41, 13);
    a[106] += pair_product_angular(s, 41, 15);
    a[107] += pair_product_angular(s, 41, 17);
    a[108] += pair_product_angular(s, 41, 19);
    a[115] += pair_product_angular(s, 43, 13);
    a[116] += pair_product_angular(s, 43, 15);
    a[117] += pair_product_angular(s, 43, 17);
    a[118] += pair_product_angular(s, 43, 19);
    a[126] += pair_product_angular(s, 45, 13);
    a[127] += pair_product_angular(s, 45, 15);
    a[128] += pair_product_angular(s, 45, 17);
    a[129] += pair_product_angular(s, 45, 19);
    a[138] += pair_product_angular(s, 47, 13);
    a[139] += pair_product_angular(s, 47, 15);
    a[140] += pair_product_angular(s, 47, 17);
    a[141] += pair_product_angular(s, 47, 19);
    /* body 6 */
    a[49] += pair_product_angular(s, 12, 0);
    a[50] += pair_product_angular(s, 12, 2);
    a[51] += pair_product_angular(s, 12, 4);
    a[6] += pair_product_angular(s, 12, 12);
    a[55] += pair_product_angular(s, 14, 0);
    a[56] += pair_product_angular(s, 14, 2);
    a[57] += pair_product_angular(s, 14, 4);
    a[61] += pair_product_angular(s, 14, 12);
    a[7] += pair_product_angular(s, 14, 14);
    /* body 7 */
    a[65] += pair_product_angular(s, 16, 6);
    a[66] += pair_product_angular(s, 16, 8);
    a[67] += pair_product_angular(s, 16, 10);
    a[8] += pair_product_angular(s, 16, 16);
    a[73] += pair_product_angular(s, 18, 6);
    a[74] += pair_product_angular(s, 18, 8);
    a[75] += pair_product_angular(s, 18, 10);
    a[78] += pair_product_angular(s, 18, 16);
    a[9] += pair_product_angular(s, 18, 18);
}

/* Pattern 1's A = L D L^T, column by column: D of the column and its inverse, then (L D) and L of each row
   below it. Then L y = b, y / D and L^T lambda = y / D (lambda in y). */
static void pattern1_factor_and_solve(MbSys *s) {
    /* a: A's diagonal; ld: its entries below the diagonal, which become those of L D; l: L's; id: 1 / D */
    mbreal *a = s->a, *ld = s->a + 34, *l = s->lv, *id = s->id, *y = s->lam;
    const mbreal *b = s->rhs;
    mbreal d;
    /* column 0 */
    d = a[0];
    id[0] = 1 / d;
    l[0] = ld[0] * id[0];
    l[1] = ld[1] * id[0];
    l[3] = ld[3] * id[0];
    l[6] = ld[6] * id[0];
    l[10] = ld[10] * id[0];
    l[15] = ld[15] * id[0];
    l[21] = ld[21] * id[0];
    l[28] = ld[28] * id[0];
    l[36] = ld[36] * id[0];
    l[65] = ld[65] * id[0];
    l[75] = ld[75] * id[0];
    l[86] = ld[86] * id[0];
    l[98] = ld[98] * id[0];
    /* column 1 */
    d = a[1] - l[0] * ld[0];
    id[1] = 1 / d;
    ld[2] = ld[2] - l[1] * ld[0];
    l[2] = ld[2] * id[1];
    ld[4] = ld[4] - l[3] * ld[0];
    l[4] = ld[4] * id[1];
    ld[7] = ld[7] - l[6] * ld[0];
    l[7] = ld[7] * id[1];
    ld[11] = ld[11] - l[10] * ld[0];
    l[11] = ld[11] * id[1];
    ld[16] = ld[16] - l[15] * ld[0];
    l[16] = ld[16] * id[1];
    ld[22] = ld[22] - l[21] * ld[0];
    l[22] = ld[22] * id[1];
    ld[29] = ld[29] - l[28] * ld[0];
    l[29] = ld[29] * id[1];
    ld[37] = ld[37] - l[36] * ld[0];
    l[37] = ld[37] * id[1];
    ld[66] = ld[66] - l[65] * ld[0];
    l[66] = ld[66] * id[1];
    ld[76] = ld[76] - l[75] * ld[0];
    l[76] = ld[76] * id[1];
    ld[87] = ld[87] - l[86] * ld[0];
    l[87] = ld[87] * id[1];
    ld[99] = ld[99] - l[98] * ld[0];
    l[99] = ld[99] * id[1];
    /* column 2 */
    d = a[2] - l[1] * ld[1] - l[2] * ld[2];
    id[2] = 1 / d;
    ld[5] = ld[5] - l[3] * ld[1] - l[4] * ld[2];
    l[5] = ld[5] * id[2];
    ld[8] = ld[8] - l[6] * ld[1] - l[7] * ld[2];
    l[8] = ld[8] * id[2];
    ld[12] = ld[12] - l[10] * ld[1] - l[11] * ld[2];
    l[12] = ld[12] * id[2];
    ld[17] = ld[17] - l[15] * ld[1] - l[16] * ld[2];
    l[17] = ld[17] * id[2];
    ld[23] = ld[23] - l[21] * ld[1] - l[22] * ld[2];
    l[23] = ld[23] * id[2];
    ld[30] = ld[30] - l[28] * ld[1] - l[29] * ld[2];
    l[30] = ld[30] * id[2];
    ld[38] = ld[38] - l[36] * ld[1] - l[37] * ld[2];
    l[38] = ld[38] * id[2];
    ld[67] = ld[67] - l[65] * ld[1] - l[66] * ld[2];
    l[67] = ld[67] * id[2];
    ld[77] = ld[77] - l[75] * ld[1] - l[76] * ld[2];
    l[77] = ld[77] * id[2];
    ld[88] = ld[88] - l[86] * ld[1] - l[87] * ld[2];
    l[88] = ld[88] * id[2];
    ld[100] = ld[100] - l[98] * ld[1] - l[99] * ld[2];
    l[100] = ld[100] * id[2];
    /* column 3 */
    d = a[3] - l[3] * ld[3] - l[4] * ld[4] - l[5] * ld[5];
    id[3] = 1 / d;
    ld[9] = ld[9] - l[6] * ld[3] - l[7] * ld[4] - l[8] * ld[5];
    l[9] = ld[9] * id[3];
    ld[13] = ld[13] - l[10] * ld[3] - l[11] * ld[4] - l[12] * ld[5];
    l[13] = ld[13] * id[3];
    ld[18] = ld[18] - l[15] * ld[3] - l[16] * ld[4] - l[17] * ld[5];
    l[18] = ld[18] * id[3];
    ld[24] = ld[24] - l[21] * ld[3] - l[22] * ld[4] - l[23] * ld[5];
    l[24] = ld[24] * id[3];
    ld[31] = ld[31] - l[28] * ld[3] - l[29] * ld[4] - l[30] * ld[5];
    l[31] = ld[31] * id[3];
    ld[39] = ld[39] - l[36] * ld[3] - l[37] * ld[4] - l[38] * ld[5];
    l[39] = ld[39] * id[3];
    ld[68] = ld[68] - l[65] * ld[3] - l[66] * ld[4] - l[67] * ld[5];
    l[68] = ld[68] * id[3];
    ld[78] = ld[78] - l[75] * ld[3] - l[76] * ld[4] - l[77] * ld[5];
    l[78] = ld[78] * id[3];
    ld[89] = ld[89] - l[86] * ld[3] - l[87] * ld[4] - l[88] * ld[5];
    l[89] = ld[89] * id[3];
    ld[101] = ld[101] - l[98] * ld[3] - l[99] * ld[4] - l[100] * ld[5];
    l[101] = ld[101] * id[3];
    /* column 4 */
    d = a[4] - l[6] * ld[6] - l[7] * ld[7] - l[8] * ld[8] - l[9] * ld[9];
    id[4] = 1 / d;
    ld[14] = ld[14] - l[10] * ld[6] - l[11] * ld[7] - l[12] * ld[8] - l[13] * ld[9];
    l[14] = ld[14] * id[4];
    ld[19] = ld[19] - l[15] * ld[6] - l[16] * ld[7] - l[17] * ld[8] - l[18] * ld[9];
    l[19] = ld[19] * id[4];
    ld[25] = ld[25] - l[21] * ld[6] - l[22] * ld[7] - l[23] * ld[8] - l[24] * ld[9];
    l[25] = ld[25] * id[4];
    ld[32] = ld[32] - l[28] * ld[6] - l[29] * ld[7] - l[30] * ld[8] - l[31] * ld[9];
    l[32] = ld[32] * id[4];
    ld[40] = ld[40] - l[36] * ld[6] - l[37] * ld[7] - l[38] * ld[8] - l[39] * ld[9];
    l[40] = ld[40] * id[4];
    ld[69] = ld[69] - l[65] * ld[6] - l[66] * ld[7] - l[67] * ld[8] - l[68] * ld[9];
    l[69] = ld[69] * id[4];
    ld[79] = ld[79] - l[75] * ld[6] - l[76] * ld[7] - l[77] * ld[8] - l[78] * ld[9];
    l[79] = ld[79] * id[4];
    ld[90] = ld[90] - l[86] * ld[6] - l[87] * ld[7] - l[88] * ld[8] - l[89] * ld[9];
    l[90] = ld[90] * id[4];
    ld[102] = ld[102] - l[98] * ld[6] - l[99] * ld[7] - l[100] * ld[8] - l[101] * ld[9];
    l[102] = ld[102] * id[4];
    /* column 5 */
    d = a[5] - l[10] * ld[10] - l[11] * ld[11] - l[12] * ld[12] - l[13] * ld[13] - l[14] * ld[14];
    id[5] = 1 / d;
    ld[20] = ld[20] - l[15] * ld[10] - l[16] * ld[11] - l[17] * ld[12] - l[18] * ld[13] - l[19] * ld[14];
    l[20] = ld[20] * id[5];
    ld[26] = ld[26] - l[21] * ld[10] - l[22] * ld[11] - l[23] * ld[12] - l[24] * ld[13] - l[25] * ld[14];
    l[26] = ld[26] * id[5];
    ld[33] = ld[33] - l[28] * ld[10] - l[29] * ld[11] - l[30] * ld[12] - l[31] * ld[13] - l[32] * ld[14];
    l[33] = ld[33] * id[5];
    ld[41] = ld[41] - l[36] * ld[10] - l[37] * ld[11] - l[38] * ld[12] - l[39] * ld[13] - l[40] * ld[14];
    l[41] = ld[41] * id[5];
    ld[70] = ld[70] - l[65] * ld[10] - l[66] * ld[11] - l[67] * ld[12] - l[68] * ld[13] - l[69] * ld[14];
    l[70] = ld[70] * id[5];
    ld[80] = ld[80] - l[75] * ld[10] - l[76] * ld[11] - l[77] * ld[12] - l[78] * ld[13] - l[79] * ld[14];
    l[80] = ld[80] * id[5];
    ld[91] = ld[91] - l[86] * ld[10] - l[87] * ld[11] - l[88] * ld[12] - l[89] * ld[13] - l[90] * ld[14];
    l[91] = ld[91] * id[5];
    ld[103] = ld[103] - l[98] * ld[10] - l[99] * ld[11] - l[100] * ld[12] - l[101] * ld[13] - l[102] * ld[14];
    l[103] = ld[103] * id[5];
    /* column 6 */
    d = a[6] - l[15] * ld[15] - l[16] * ld[16] - l[17] * ld[17] - l[18] * ld[18] - l[19] * ld[19] - l[20] * ld[20];
    id[6] = 1 / d;
    ld[27] = ld[27] - l[21] * ld[15] - l[22] * ld[16] - l[23] * ld[17] - l[24] * ld[18] - l[25] * ld[19]
        - l[26] * ld[20];
    l[27] = ld[27] * id[6];
    ld[34] = ld[34] - l[28] * ld[15] - l[29] * ld[16] - l[30] * ld[17] - l[31] * ld[18] - l[32] * ld[19]
        - l[33] * ld[20];
    l[34] = ld[34] * id[6];
    ld[42] = ld[42] - l[36] * ld[15] - l[37] * ld[16] - l[38] * ld[17] - l[39] * ld[18] - l[40] * ld[19]
        - l[41] * ld[20];
    l[42] = ld[42] * id[6];
    ld[71] = ld[71] - l[65] * ld[15] - l[66] * ld[16] - l[67] * ld[17] - l[68] * ld[18] - l[69] * ld[19]
        - l[70] * ld[20];
    l[71] = ld[71] * id[6];
    ld[81] = ld[81] - l[75] * ld[15] - l[76] * ld[16] - l[77] * ld[17] - l[78] * ld[18] - l[79] * ld[19]
        - l[80] * ld[20];
    l[81] = ld[81] * id[6];
    ld[92] = ld[92] - l[86] * ld[15] - l[87] * ld[16] - l[88] * ld[17] - l[89] * ld[18] - l[90] * ld[19]
        - l[91] * ld[20];
    l[92] = ld[92] * id[6];
    ld[104] = ld[104] - l[98] * ld[15] - l[99] * ld[16] - l[100] * ld[17] - l[101] * ld[18] - l[102] * ld[19]
        - l[103] * ld[20];
    l[104] = ld[104] * id[6];
    /* column 7 */
    d = a[7] - l[21] * ld[21] - l[22] * ld[22] - l[23] * ld[23] - l[24] * ld[24] - l[25] * ld[25] - l[26] * ld[26]
        - l[27] * ld[27];
    id[7] = 1 / d;
    ld[35] = ld[35] - l[28] * ld[21] - l[29] * ld[22] - l[30] * ld[23] - l[31] * ld[24] - l[32] * ld[25]
        - l[33] * ld[26] - l[34] * ld[27];
    l[35] = ld[35] * id[7];
    ld[43] = ld[43] - l[36] * ld[21] - l[37] * ld[22] - l[38] * ld[23] - l[39] * ld[24] - l[40] * ld[25]
        - l[41] * ld[26] - l[42] * ld[27];
    l[43] = ld[43] * id[7];
    ld[72] = ld[72] - l[65] * ld[21] - l[66] * ld[22] - l[67] * ld[23] - l[68] * ld[24] - l[69] * ld[25]
        - l[70] * ld[26] - l[71] * ld[27];
    l[72] = ld[72] * id[7];
    ld[82] = ld[82] - l[75] * ld[21] - l[76] * ld[22] - l[77] * ld[23] - l[78] * ld[24] - l[79] * ld[25]
        - l[80] * ld[26] - l[81] * ld[27];
    l[82] = ld[82] * id[7];
    ld[93] = ld[93] - l[86] * ld[21] - l[87] * ld[22] - l[88] * ld[23] - l[89] * ld[24] - l[90] * ld[25]
        - l[91] * ld[26] - l[92] * ld[27];
    l[93] = ld[93] * id[7];
    ld[105] = ld[105] - l[98] * ld[21] - l[99] * ld[22] - l[100] * ld[23] - l[101] * ld[24] - l[102] * ld[25]
        - l[103] * ld[26] - l[104] * ld[27];
    l[105] = ld[105] * id[7];
    /* column 8 */
    d = a[8] - l[28] * ld[28] - l[29] * ld[29] - l[30] * ld[30] - l[31] * ld[31] - l[32] * ld[32] - l[33] * ld[33]
        - l[34] * ld[34] - l[35] * ld[35];
    id[8] = 1 / d;
    ld[44] = ld[44] - l[36] * ld[28] - l[37] * ld[29] - l[38] * ld[30] - l[39] * ld[31] - l[40] * ld[32]
        - l[41] * ld[33] - l[42] * ld[34] - l[43] * ld[35];
    l[44] = ld[44] * id[8];
    ld[73] = ld[73] - l[65] * ld[28] - l[66] * ld[29] - l[67] * ld[30] - l[68] * ld[31] - l[69] * ld[32]
        - l[70] * ld[33] - l[71] * ld[34] - l[72] * ld[35];
    l[73] = ld[73] * id[8];
    ld[83] = ld[83] - l[75] * ld[28] - l[76] * ld[29] - l[77] * ld[30] - l[78] * ld[31] - l[79] * ld[32]
        - l[80] * ld[33] - l[81] * ld[34] - l[82] * ld[35];
    l[83] = ld[83] * id[8];
    ld[94] = ld[94] - l[86] * ld[28] - l[87] * ld[29] - l[88] * ld[30] - l[89] * ld[31] - l[90] * ld[32]
        - l[91] * ld[33] - l[92] * ld[34] - l[93] * ld[35];
    l[94] = ld[94] * id[8];
    ld[106] = ld[106] - l[98] * ld[28] - l[99] * ld[29] - l[100] * ld[30] - l[101] * ld[31] - l[102] * ld[32]
        - l[103] * ld[33] - l[104] * ld[34] - l[105] * ld[35];
    l[106] = ld[106] * id[8];
    /* column 9 */
    d = a[9] - l[36] * ld[36] - l[37] * ld[37] - l[38] * ld[38] - l[39] * ld[39] - l[40] * ld[40] - l[41] * ld[41]
        - l[42] * ld[42] - l[43] * ld[43] - l[44] * ld[44];
    id[9] = 1 / d;
    ld[74] = ld[74] - l[65] * ld[36] - l[66] * ld[37] - l[67] * ld[38] - l[68] * ld[39] - l[69] * ld[40]
        - l[70] * ld[41] - l[71] * ld[42] - l[72] * ld[43] - l[73] * ld[44];
    l[74] = ld[74] * id[9];
    ld[84] = ld[84] - l[75] * ld[36] - l[76] * ld[37] - l[77] * ld[38] - l[78] * ld[39] - l[79] * ld[40]
        - l[80] * ld[41] - l[81] * ld[42] - l[82] * ld[43] - l[83] * ld[44];
    l[84] = ld[84] * id[9];
    ld[95] = ld[95] - l[86] * ld[36] - l[87] * ld[37] - l[88] * ld[38] - l[89] * ld[39] - l[90] * ld[40]
        - l[91] * ld[41] - l[92] * ld[42] - l[93] * ld[43] - l[94] * ld[44];
    l[95] = ld[95] * id[9];
    ld[107] = ld[107] - l[98] * ld[36] - l[99] * ld[37] - l[100] * ld[38] - l[101] * ld[39] - l[102] * ld[40]
        - l[103] * ld[41] - l[104] * ld[42] - l[105] * ld[43] - l[106] * ld[44];
    l[107] = ld[107] * id[9];
    /* column 10 */
    d = a[10];
    id[10] = 1 / d;
    l[45] = ld[45] * id[10];
    l[46] = ld[46] * id[10];
    l[48] = ld[48] * id[10];
    l[51] = ld[51] * id[10];
    l[111] = ld[111] * id[10];
    l[120] = ld[120] * id[10];
    l[130] = ld[130] * id[10];
    l[141] = ld[141] * id[10];
    l[153] = ld[153] * id[10];
    /* column 11 */
    d = a[11] - l[45] * ld[45];
    id[11] = 1 / d;
    ld[47] = ld[47] - l[46] * ld[45];
    l[47] = ld[47] * id[11];
    ld[49] = ld[49] - l[48] * ld[45];
    l[49] = ld[49] * id[11];
    ld[52] = ld[52] - l[51] * ld[45];
    l[52] = ld[52] * id[11];
    ld[112] = ld[112] - l[111] * ld[45];
    l[112] = ld[112] * id[11];
    ld[121] = ld[121] - l[120] * ld[45];
    l[121] = ld[121] * id[11];
    ld[131] = ld[131] - l[130] * ld[45];
    l[131] = ld[131] * id[11];
    ld[142] = ld[142] - l[141] * ld[45];
    l[142] = ld[142] * id[11];
    ld[154] = ld[154] - l[153] * ld[45];
    l[154] = ld[154] * id[11];
    /* column 12 */
    d = a[12] - l[46] * ld[46] - l[47] * ld[47];
    id[12] = 1 / d;
    ld[50] = ld[50] - l[48] * ld[46] - l[49] * ld[47];
    l[50] = ld[50] * id[12];
    ld[53] = ld[53] - l[51] * ld[46] - l[52] * ld[47];
    l[53] = ld[53] * id[12];
    ld[113] = ld[113] - l[111] * ld[46] - l[112] * ld[47];
    l[113] = ld[113] * id[12];
    ld[122] = ld[122] - l[120] * ld[46] - l[121] * ld[47];
    l[122] = ld[122] * id[12];
    ld[132] = ld[132] - l[130] * ld[46] - l[131] * ld[47];
    l[132] = ld[132] * id[12];
    ld[143] = ld[143] - l[141] * ld[46] - l[142] * ld[47];
    l[143] = ld[143] * id[12];
    ld[155] = ld[155] - l[153] * ld[46] - l[154] * ld[47];
    l[155] = ld[155] * id[12];
    /* column 13 */
    d = a[13] - l[48] * ld[48] - l[49] * ld[49] - l[50] * ld[50];
    id[13] = 1 / d;
    ld[54] = ld[54] - l[51] * ld[48] - l[52] * ld[49] - l[53] * ld[50];
    l[54] = ld[54] * id[13];
    ld[114] = ld[114] - l[111] * ld[48] - l[112] * ld[49] - l[113] * ld[50];
    l[114] = ld[114] * id[13];
    ld[123] = ld[123] - l[120] * ld[48] - l[121] * ld[49] - l[122] * ld[50];
    l[123] = ld[123] * id[13];
    ld[133] = ld[133] - l[130] * ld[48] - l[131] * ld[49] - l[132] * ld[50];
    l[133] = ld[133] * id[13];
    ld[144] = ld[144] - l[141] * ld[48] - l[142] * ld[49] - l[143] * ld[50];
    l[144] = ld[144] * id[13];
    ld[156] = ld[156] - l[153] * ld[48] - l[154] * ld[49] - l[155] * ld[50];
    l[156] = ld[156] * id[13];
    /* column 14 */
    d = a[14] - l[51] * ld[51] - l[52] * ld[52] - l[53] * ld[53] - l[54] * ld[54];
    id[14] = 1 / d;
    ld[115] = ld[115] - l[111] * ld[51] - l[112] * ld[52] - l[113] * ld[53] - l[114] * ld[54];
    l[115] = ld[115] * id[14];
    ld[124] = ld[124] - l[120] * ld[51] - l[121] * ld[52] - l[122] * ld[53] - l[123] * ld[54];
    l[124] = ld[124] * id[14];
    ld[134] = ld[134] - l[130] * ld[51] - l[131] * ld[52] - l[132] * ld[53] - l[133] * ld[54];
    l[134] = ld[134] * id[14];
    ld[145] = ld[145] - l[141] * ld[51] - l[142] * ld[52] - l[143] * ld[53] - l[144] * ld[54];
    l[145] = ld[145] * id[14];
    ld[157] = ld[157] - l[153] * ld[51] - l[154] * ld[52] - l[155] * ld[53] - l[156] * ld[54];
    l[157] = ld[157] * id[14];
    /* column 15 */
    d = a[15];
    id[15] = 1 / d;
    l[55] = ld[55] * id[15];
    l[56] = ld[56] * id[15];
    l[58] = ld[58] * id[15];
    l[61] = ld[61] * id[15];
    l[166] = ld[166] * id[15];
    l[180] = ld[180] * id[15];
    l[195] = ld[195] * id[15];
    l[211] = ld[211] * id[15];
    l[228] = ld[228] * id[15];
    /* column 16 */
    d = a[16] - l[55] * ld[55];
    id[16] = 1 / d;
    ld[57] = ld[57] - l[56] * ld[55];
    l[57] = ld[57] * id[16];
    ld[59] = ld[59] - l[58] * ld[55];
    l[59] = ld[59] * id[16];
    ld[62] = ld[62] - l[61] * ld[55];
    l[62] = ld[62] * id[16];
    ld[167] = ld[167] - l[166] * ld[55];
    l[167] = ld[167] * id[16];
    ld[181] = ld[181] - l[180] * ld[55];
    l[181] = ld[181] * id[16];
    ld[196] = ld[196] - l[195] * ld[55];
    l[196] = ld[196] * id[16];
    ld[212] = ld[212] - l[211] * ld[55];
    l[212] = ld[212] * id[16];
    ld[229] = ld[229] - l[228] * ld[55];
    l[229] = ld[229] * id[16];
    /* column 17 */
    d = a[17] - l[56] * ld[56] - l[57] * ld[57];
    id[17] = 1 / d;
    ld[60] = ld[60] - l[58] * ld[56] - l[59] * ld[57];
    l[60] = ld[60] * id[17];
    ld[63] = ld[63] - l[61] * ld[56] - l[62] * ld[57];
    l[63] = ld[63] * id[17];
    ld[168] = ld[168] - l[166] * ld[56] - l[167] * ld[57];
    l[168] = ld[168] * id[17];
    ld[182] = ld[182] - l[180] * ld[56] - l[181] * ld[57];
    l[182] = ld[182] * id[17];
    ld[197] = ld[197] - l[195] * ld[56] - l[196] * ld[57];
    l[197] = ld[197] * id[17];
    ld[213] = ld[213] - l[211] * ld[56] - l[212] * ld[57];
    l[213] = ld[213] * id[17];
    ld[230] = ld[230] - l[228] * ld[56] - l[229] * ld[57];
    l[230] = ld[230] * id[17];
    /* column 18 */
    d = a[18] - l[58] * ld[58] - l[59] * ld[59] - l[60] * ld[60];
    id[18] = 1 / d;
    ld[64] = ld[64] - l[61] * ld[58] - l[62] * ld[59] - l[63] * ld[60];
    l[64] = ld[64] * id[18];
    ld[169] = ld[169] - l[166] * ld[58] - l[167] * ld[59] - l[168] * ld[60];
    l[169] = ld[169] * id[18];
    ld[183] = ld[183] - l[180] * ld[58] - l[181] * ld[59] - l[182] * ld[60];
    l[183] = ld[183] * id[18];
    ld[198] = ld[198] - l[195] * ld[58] - l[196] * ld[59] - l[197] * ld[60];
    l[198] = ld[198] * id[18];
    ld[214] = ld[214] - l[211] * ld[58] - l[212] * ld[59] - l[213] * ld[60];
    l[214] = ld[214] * id[18];
    ld[231] = ld[231] - l[228] * ld[58] - l[229] * ld[59] - l[230] * ld[60];
    l[231] = ld[231] * id[18];
    /* column 19 */
    d = a[19] - l[61] * ld[61] - l[62] * ld[62] - l[63] * ld[63] - l[64] * ld[64];
    id[19] = 1 / d;
    ld[170] = ld[170] - l[166] * ld[61] - l[167] * ld[62] - l[168] * ld[63] - l[169] * ld[64];
    l[170] = ld[170] * id[19];
    ld[184] = ld[184] - l[180] * ld[61] - l[181] * ld[62] - l[182] * ld[63] - l[183] * ld[64];
    l[184] = ld[184] * id[19];
    ld[199] = ld[199] - l[195] * ld[61] - l[196] * ld[62] - l[197] * ld[63] - l[198] * ld[64];
    l[199] = ld[199] * id[19];
    ld[215] = ld[215] - l[211] * ld[61] - l[212] * ld[62] - l[213] * ld[63] - l[214] * ld[64];
    l[215] = ld[215] * id[19];
    ld[232] = ld[232] - l[228] * ld[61] - l[229] * ld[62] - l[230] * ld[63] - l[231] * ld[64];
    l[232] = ld[232] * id[19];
    /* column 20 */
    d = a[20] - l[65] * ld[65] - l[66] * ld[66] - l[67] * ld[67] - l[68] * ld[68] - l[69] * ld[69] - l[70] * ld[70]
        - l[71] * ld[71] - l[72] * ld[72] - l[73] * ld[73] - l[74] * ld[74];
    id[20] = 1 / d;
    ld[85] = ld[85] - l[75] * ld[65] - l[76] * ld[66] - l[77] * ld[67] - l[78] * ld[68] - l[79] * ld[69]
        - l[80] * ld[70] - l[81] * ld[71] - l[82] * ld[72] - l[83] * ld[73] - l[84] * ld[74];
    l[85] = ld[85] * id[20];
    ld[96] = ld[96] - l[86] * ld[65] - l[87] * ld[66] - l[88] * ld[67] - l[89] * ld[68] - l[90] * ld[69]
        - l[91] * ld[70] - l[92] * ld[71] - l[93] * ld[72] - l[94] * ld[73] - l[95] * ld[74];
    l[96] = ld[96] * id[20];
    ld[108] = ld[108] - l[98] * ld[65] - l[99] * ld[66] - l[100] * ld[67] - l[101] * ld[68] - l[102] * ld[69]
        - l[103] * ld[70] - l[104] * ld[71] - l[105] * ld[72] - l[106] * ld[73] - l[107] * ld[74];
    l[108] = ld[108] * id[20];
    l[116] = ld[116] * id[20];
    l[125] = ld[125] * id[20];
    l[135] = ld[135] * id[20];
    l[146] = ld[146] * id[20];
    l[158] = ld[158] * id[20];
    l[171] = ld[171] * id[20];
    l[185] = ld[185] * id[20];
    l[200] = ld[200] * id[20];
    l[216] = ld[216] * id[20];
    l[233] = ld[233] * id[20];
    /* column 21 */
    d = a[21] - l[75] * ld[75] - l[76] * ld[76] - l[77] * ld[77] - l[78] * ld[78] - l[79] * ld[79] - l[80] * ld[80]
        - l[81] * ld[81] - l[82] * ld[82] - l[83] * ld[83] - l[84] * ld[84] - l[85] * ld[85];
    id[21] = 1 / d;
    ld[97] = ld[97] - l[86] * ld[75] - l[87] * ld[76] - l[88] * ld[77] - l[89] * ld[78] - l[90] * ld[79]
        - l[91] * ld[80] - l[92] * ld[81] - l[93] * ld[82] - l[94] * ld[83] - l[95] * ld[84] - l[96] * ld[85];
    l[97] = ld[97] * id[21];
    ld[109] = ld[109] - l[98] * ld[75] - l[99] * ld[76] - l[100] * ld[77] - l[101] * ld[78] - l[102] * ld[79]
        - l[103] * ld[80] - l[104] * ld[81] - l[105] * ld[82] - l[106] * ld[83] - l[107] * ld[84] - l[108] * ld[85];
    l[109] = ld[109] * id[21];
    ld[117] = ld[117] - l[116] * ld[85];
    l[117] = ld[117] * id[21];
    ld[126] = ld[126] - l[125] * ld[85];
    l[126] = ld[126] * id[21];
    ld[136] = ld[136] - l[135] * ld[85];
    l[136] = ld[136] * id[21];
    ld[147] = ld[147] - l[146] * ld[85];
    l[147] = ld[147] * id[21];
    ld[159] = ld[159] - l[158] * ld[85];
    l[159] = ld[159] * id[21];
    ld[172] = ld[172] - l[171] * ld[85];
    l[172] = ld[172] * id[21];
    ld[186] = ld[186] - l[185] * ld[85];
    l[186] = ld[186] * id[21];
    ld[201] = ld[201] - l[200] * ld[85];
    l[201] = ld[201] * id[21];
    ld[217] = ld[217] - l[216] * ld[85];
    l[217] = ld[217] * id[21];
    ld[234] = ld[234] - l[233] * ld[85];
    l[234] = ld[234] * id[21];
    /* column 22 */
    d = a[22] - l[86] * ld[86] - l[87] * ld[87] - l[88] * ld[88] - l[89] * ld[89] - l[90] * ld[90] - l[91] * ld[91]
        - l[92] * ld[92] - l[93] * ld[93] - l[94] * ld[94] - l[95] * ld[95] - l[96] * ld[96] - l[97] * ld[97];
    id[22] = 1 / d;
    ld[110] = ld[110] - l[98] * ld[86] - l[99] * ld[87] - l[100] * ld[88] - l[101] * ld[89] - l[102] * ld[90]
        - l[103] * ld[91] - l[104] * ld[92] - l[105] * ld[93] - l[106] * ld[94] - l[107] * ld[95] - l[108] * ld[96]
        - l[109] * ld[97];
    l[110] = ld[110] * id[22];
    ld[118] = ld[118] - l[116] * ld[96] - l[117] * ld[97];
    l[118] = ld[118] * id[22];
    ld[127] = ld[127] - l[125] * ld[96] - l[126] * ld[97];
    l[127] = ld[127] * id[22];
    ld[137] = ld[137] - l[135] * ld[96] - l[136] * ld[97];
    l[137] = ld[137] * id[22];
    ld[148] = ld[148] - l[146] * ld[96] - l[147] * ld[97];
    l[148] = ld[148] * id[22];
    ld[160] = ld[160] - l[158] * ld[96] - l[159] * ld[97];
    l[160] = ld[160] * id[22];
    ld[173] = ld[173] - l[171] * ld[96] - l[172] * ld[97];
    l[173] = ld[173] * id[22];
    ld[187] = ld[187] - l[185] * ld[96] - l[186] * ld[97];
    l[187] = ld[187] * id[22];
    ld[202] = ld[202] - l[200] * ld[96] - l[201] * ld[97];
    l[202] = ld[202] * id[22];
    ld[218] = ld[218] - l[216] * ld[96] - l[217] * ld[97];
    l[218] = ld[218] * id[22];
    ld[235] = ld[235] - l[233] * ld[96] - l[234] * ld[97];
    l[235] = ld[235] * id[22];
    /* column 23 */
    d = a[23] - l[98] * ld[98] - l[99] * ld[99] - l[100] * ld[100] - l[101] * ld[101] - l[102] * ld[102]
        - l[103] * ld[103] - l[104] * ld[104] - l[105] * ld[105] - l[106] * ld[106] - l[107] * ld[107]
        - l[108] * ld[108] - l[109] * ld[109] - l[110] * ld[110];
    id[23] = 1 / d;
    ld[119] = ld[119] - l[116] * ld[108] - l[117] * ld[109] - l[118] * ld[110];
    l[119] = ld[119] * id[23];
    ld[128] = ld[128] - l[125] * ld[108] - l[126] * ld[109] - l[127] * ld[110];
    l[128] = ld[128] * id[23];
    ld[138] = ld[138] - l[135] * ld[108] - l[136] * ld[109] - l[137] * ld[110];
    l[138] = ld[138] * id[23];
    ld[149] = ld[149] - l[146] * ld[108] - l[147] * ld[109] - l[148] * ld[110];
    l[149] = ld[149] * id[23];
    ld[161] = ld[161] - l[158] * ld[108] - l[159] * ld[109] - l[160] * ld[110];
    l[161] = ld[161] * id[23];
    ld[174] = ld[174] - l[171] * ld[108] - l[172] * ld[109] - l[173] * ld[110];
    l[174] = ld[174] * id[23];
    ld[188] = ld[188] - l[185] * ld[108] - l[186] * ld[109] - l[187] * ld[110];
    l[188] = ld[188] * id[23];
    ld[203] = ld[203] - l[200] * ld[108] - l[201] * ld[109] - l[202] * ld[110];
    l[203] = ld[203] * id[23];
    ld[219] = ld[219] - l[216] * ld[108] - l[217] * ld[109] - l[218] * ld[110];
    l[219] = ld[219] * id[23];
    ld[236] = ld[236] - l[233] * ld[108] - l[234] * ld[109] - l[235] * ld[110];
    l[236] = ld[236] * id[23];
    /* column 24 */
    d = a[24] - l[111] * ld[111] - l[112] * ld[112] - l[113] * ld[113] - l[114] * ld[114] - l[115] * ld[115]
        - l[116] * ld[116] - l[117] * ld[117] - l[118] * ld[118] - l[119] * ld[119];
    id[24] = 1 / d;
    ld[129] = ld[129] - l[120] * ld[111] - l[121] * ld[112] - l[122] * ld[113] - l[123] * ld[114] - l[124] * ld[115]
        - l[125] * ld[116] - l[126] * ld[117] - l[127] * ld[118] - l[128] * ld[119];
    l[129] = ld[129] * id[24];
    ld[139] = ld[139] - l[130] * ld[111] - l[131] * ld[112] - l[132] * ld[113] - l[133] * ld[114] - l[134] * ld[115]
        - l[135] * ld[116] - l[136] * ld[117] - l[137] * ld[118] - l[138] * ld[119];
    l[139] = ld[139] * id[24];
    ld[150] = ld[150] - l[141] * ld[111] - l[142] * ld[112] - l[143] * ld[113] - l[144] * ld[114] - l[145] * ld[115]
        - l[146] * ld[116] - l[147] * ld[117] - l[148] * ld[118] - l[149] * ld[119];
    l[150] = ld[150] * id[24];
    ld[162] = ld[162] - l[153] * ld[111] - l[154] * ld[112] - l[155] * ld[113] - l[156] * ld[114] - l[157] * ld[115]
        - l[158] * ld[116] - l[159] * ld[117] - l[160] * ld[118] - l[161] * ld[119];
    l[162] = ld[162] * id[24];
    ld[175] = ld[175] - l[171] * ld[116] - l[172] * ld[117] - l[173] * ld[118] - l[174] * ld[119];
    l[175] = ld[175] * id[24];
    ld[189] = ld[189] - l[185] * ld[116] - l[186] * ld[117] - l[187] * ld[118] - l[188] * ld[119];
    l[189] = ld[189] * id[24];
    ld[204] = ld[204] - l[200] * ld[116] - l[201] * ld[117] - l[202] * ld[118] - l[203] * ld[119];
    l[204] = ld[204] * id[24];
    ld[220] = ld[220] - l[216] * ld[116] - l[217] * ld[117] - l[218] * ld[118] - l[219] * ld[119];
    l[220] = ld[220] * id[24];
    ld[237] = ld[237] - l[233] * ld[116] - l[234] * ld[117] - l[235] * ld[118] - l[236] * ld[119];
    l[237] = ld[237] * id[24];
    /* column 25 */
    d = a[25] - l[120] * ld[120] - l[121] * ld[121] - l[122] * ld[122] - l[123] * ld[123] - l[124] * ld[124]
        - l[125] * ld[125] - l[126] * ld[126] - l[127] * ld[127] - l[128] * ld[128] - l[129] * ld[129];
    id[25] = 1 / d;
    ld[140] = ld[140] - l[130] * ld[120] - l[131] * ld[121] - l[132] * ld[122] - l[133] * ld[123] - l[134] * ld[124]
        - l[135] * ld[125] - l[136] * ld[126] - l[137] * ld[127] - l[138] * ld[128] - l[139] * ld[129];
    l[140] = ld[140] * id[25];
    ld[151] = ld[151] - l[141] * ld[120] - l[142] * ld[121] - l[143] * ld[122] - l[144] * ld[123] - l[145] * ld[124]
        - l[146] * ld[125] - l[147] * ld[126] - l[148] * ld[127] - l[149] * ld[128] - l[150] * ld[129];
    l[151] = ld[151] * id[25];
    ld[163] = ld[163] - l[153] * ld[120] - l[154] * ld[121] - l[155] * ld[122] - l[156] * ld[123] - l[157] * ld[124]
        - l[158] * ld[125] - l[159] * ld[126] - l[160] * ld[127] - l[161] * ld[128] - l[162] * ld[129];
    l[163] = ld[163] * id[25];
    ld[176] = ld[176] - l[171] * ld[125] - l[172] * ld[126] - l[173] * ld[127] - l[174] * ld[128] - l[175] * ld[129];
    l[176] = ld[176] * id[25];
    ld[190] = ld[190] - l[185] * ld[125] - l[186] * ld[126] - l[187] * ld[127] - l[188] * ld[128] - l[189] * ld[129];
    l[190] = ld[190] * id[25];
    ld[205] = ld[205] - l[200] * ld[125] - l[201] * ld[126] - l[202] * ld[127] - l[203] * ld[128] - l[204] * ld[129];
    l[205] = ld[205] * id[25];
    ld[221] = ld[221] - l[216] * ld[125] - l[217] * ld[126] - l[218] * ld[127] - l[219] * ld[128] - l[220] * ld[129];
    l[221] = ld[221] * id[25];
    ld[238] = ld[238] - l[233] * ld[125] - l[234] * ld[126] - l[235] * ld[127] - l[236] * ld[128] - l[237] * ld[129];
    l[238] = ld[238] * id[25];
    /* column 26 */
    d = a[26] - l[130] * ld[130] - l[131] * ld[131] - l[132] * ld[132] - l[133] * ld[133] - l[134] * ld[134]
        - l[135] * ld[135] - l[136] * ld[136] - l[137] * ld[137] - l[138] * ld[138] - l[139] * ld[139]
        - l[140] * ld[140];
    id[26] = 1 / d;
    ld[152] = ld[152] - l[141] * ld[130] - l[142] * ld[131] - l[143] * ld[132] - l[144] * ld[133] - l[145] * ld[134]
        - l[146] * ld[135] - l[147] * ld[136] - l[148] * ld[137] - l[149] * ld[138] - l[150] * ld[139]
        - l[151] * ld[140];
    l[152] = ld[152] * id[26];
    ld[164] = ld[164] - l[153] * ld[130] - l[154] * ld[131] - l[155] * ld[132] - l[156] * ld[133] - l[157] * ld[134]
        - l[158] * ld[135] - l[159] * ld[136] - l[160] * ld[137] - l[161] * ld[138] - l[162] * ld[139]
        - l[163] * ld[140];
    l[164] = ld[164] * id[26];
    ld[177] = ld[177] - l[171] * ld[135] - l[172] * ld[136] - l[173] * ld[137] - l[174] * ld[138] - l[175] * ld[139]
        - l[176] * ld[140];
    l[177] = ld[177] * id[26];
    ld[191] = ld[191] - l[185] * ld[135] - l[186] * ld[136] - l[187] * ld[137] - l[188] * ld[138] - l[189] * ld[139]
        - l[190] * ld[140];
    l[191] = ld[191] * id[26];
    ld[206] = ld[206] - l[200] * ld[135] - l[201] * ld[136] - l[202] * ld[137] - l[203] * ld[138] - l[204] * ld[139]
        - l[205] * ld[140];
    l[206] = ld[206] * id[26];
    ld[222] = ld[222] - l[216] * ld[135] - l[217] * ld[136] - l[218] * ld[137] - l[219] * ld[138] - l[220] * ld[139]
        - l[221] * ld[140];
    l[222] = ld[222] * id[26];
    ld[239] = ld[239] - l[233] * ld[135] - l[234] * ld[136] - l[235] * ld[137] - l[236] * ld[138] - l[237] * ld[139]
        - l[238] * ld[140];
    l[239] = ld[239] * id[26];
    /* column 27 */
    d = a[27] - l[141] * ld[141] - l[142] * ld[142] - l[143] * ld[143] - l[144] * ld[144] - l[145] * ld[145]
        - l[146] * ld[146] - l[147] * ld[147] - l[148] * ld[148] - l[149] * ld[149] - l[150] * ld[150]
        - l[151] * ld[151] - l[152] * ld[152];
    id[27] = 1 / d;
    ld[165] = ld[165] - l[153] * ld[141] - l[154] * ld[142] - l[155] * ld[143] - l[156] * ld[144] - l[157] * ld[145]
        - l[158] * ld[146] - l[159] * ld[147] - l[160] * ld[148] - l[161] * ld[149] - l[162] * ld[150]
        - l[163] * ld[151] - l[164] * ld[152];
    l[165] = ld[165] * id[27];
    ld[178] = ld[178] - l[171] * ld[146] - l[172] * ld[147] - l[173] * ld[148] - l[174] * ld[149] - l[175] * ld[150]
        - l[176] * ld[151] - l[177] * ld[152];
    l[178] = ld[178] * id[27];
    ld[192] = ld[192] - l[185] * ld[146] - l[186] * ld[147] - l[187] * ld[148] - l[188] * ld[149] - l[189] * ld[150]
        - l[190] * ld[151] - l[191] * ld[152];
    l[192] = ld[192] * id[27];
    ld[207] = ld[207] - l[200] * ld[146] - l[201] * ld[147] - l[202] * ld[148] - l[203] * ld[149] - l[204] * ld[150]
        - l[205] * ld[151] - l[206] * ld[152];
    l[207] = ld[207] * id[27];
    ld[223] = ld[223] - l[216] * ld[146] - l[217] * ld[147] - l[218] * ld[148] - l[219] * ld[149] - l[220] * ld[150]
        - l[221] * ld[151] - l[222] * ld[152];
    l[223] = ld[223] * id[27];
    ld[240] = ld[240] - l[233] * ld[146] - l[234] * ld[147] - l[235] * ld[148] - l[236] * ld[149] - l[237] * ld[150]
        - l[238] * ld[151] - l[239] * ld[152];
    l[240] = ld[240] * id[27];
    /* column 28 */
    d = a[28] - l[153] * ld[153] - l[154] * ld[154] - l[155] * ld[155] - l[156] * ld[156] - l[157] * ld[157]
        - l[158] * ld[158] - l[159] * ld[159] - l[160] * ld[160] - l[161] * ld[161] - l[162] * ld[162]
        - l[163] * ld[163] - l[164] * ld[164] - l[165] * ld[165];
    id[28] = 1 / d;
    ld[179] = ld[179] - l[171] * ld[158] - l[172] * ld[159] - l[173] * ld[160] - l[174] * ld[161] - l[175] * ld[162]
        - l[176] * ld[163] - l[177] * ld[164] - l[178] * ld[165];
    l[179] = ld[179] * id[28];
    ld[193] = ld[193] - l[185] * ld[158] - l[186] * ld[159] - l[187] * ld[160] - l[188] * ld[161] - l[189] * ld[162]
        - l[190] * ld[163] - l[191] * ld[164] - l[192] * ld[165];
    l[193] = ld[193] * id[28];
    ld[208] = ld[208] - l[200] * ld[158] - l[201] * ld[159] - l[202] * ld[160] - l[203] * ld[161] - l[204] * ld[162]
        - l[205] * ld[163] - l[206] * ld[164] - l[207] * ld[165];
    l[208] = ld[208] * id[28];
    ld[224] = ld[224] - l[216] * ld[158] - l[217] * ld[159] - l[218] * ld[160] - l[219] * ld[161] - l[220] * ld[162]
        - l[221] * ld[163] - l[222] * ld[164] - l[223] * ld[165];
    l[224] = ld[224] * id[28];
    ld[241] = ld[241] - l[233] * ld[158] - l[234] * ld[159] - l[235] * ld[160] - l[236] * ld[161] - l[237] * ld[162]
        - l[238] * ld[163] - l[239] * ld[164] - l[240] * ld[165];
    l[241] = ld[241] * id[28];
    /* column 29 */
    d = a[29] - l[166] * ld[166] - l[167] * ld[167] - l[168] * ld[168] - l[169] * ld[169] - l[170] * ld[170]
        - l[171] * ld[171] - l[172] * ld[172] - l[173] * ld[173] - l[174] * ld[174] - l[175] * ld[175]
        - l[176] * ld[176] - l[177] * ld[177] - l[178] * ld[178] - l[179] * ld[179];
    id[29] = 1 / d;
    ld[194] = ld[194] - l[180] * ld[166] - l[181] * ld[167] - l[182] * ld[168] - l[183] * ld[169] - l[184] * ld[170]
        - l[185] * ld[171] - l[186] * ld[172] - l[187] * ld[173] - l[188] * ld[174] - l[189] * ld[175]
        - l[190] * ld[176] - l[191] * ld[177] - l[192] * ld[178] - l[193] * ld[179];
    l[194] = ld[194] * id[29];
    ld[209] = ld[209] - l[195] * ld[166] - l[196] * ld[167] - l[197] * ld[168] - l[198] * ld[169] - l[199] * ld[170]
        - l[200] * ld[171] - l[201] * ld[172] - l[202] * ld[173] - l[203] * ld[174] - l[204] * ld[175]
        - l[205] * ld[176] - l[206] * ld[177] - l[207] * ld[178] - l[208] * ld[179];
    l[209] = ld[209] * id[29];
    ld[225] = ld[225] - l[211] * ld[166] - l[212] * ld[167] - l[213] * ld[168] - l[214] * ld[169] - l[215] * ld[170]
        - l[216] * ld[171] - l[217] * ld[172] - l[218] * ld[173] - l[219] * ld[174] - l[220] * ld[175]
        - l[221] * ld[176] - l[222] * ld[177] - l[223] * ld[178] - l[224] * ld[179];
    l[225] = ld[225] * id[29];
    ld[242] = ld[242] - l[228] * ld[166] - l[229] * ld[167] - l[230] * ld[168] - l[231] * ld[169] - l[232] * ld[170]
        - l[233] * ld[171] - l[234] * ld[172] - l[235] * ld[173] - l[236] * ld[174] - l[237] * ld[175]
        - l[238] * ld[176] - l[239] * ld[177] - l[240] * ld[178] - l[241] * ld[179];
    l[242] = ld[242] * id[29];
    /* column 30 */
    d = a[30] - l[180] * ld[180] - l[181] * ld[181] - l[182] * ld[182] - l[183] * ld[183] - l[184] * ld[184]
        - l[185] * ld[185] - l[186] * ld[186] - l[187] * ld[187] - l[188] * ld[188] - l[189] * ld[189]
        - l[190] * ld[190] - l[191] * ld[191] - l[192] * ld[192] - l[193] * ld[193] - l[194] * ld[194];
    id[30] = 1 / d;
    ld[210] = ld[210] - l[195] * ld[180] - l[196] * ld[181] - l[197] * ld[182] - l[198] * ld[183] - l[199] * ld[184]
        - l[200] * ld[185] - l[201] * ld[186] - l[202] * ld[187] - l[203] * ld[188] - l[204] * ld[189]
        - l[205] * ld[190] - l[206] * ld[191] - l[207] * ld[192] - l[208] * ld[193] - l[209] * ld[194];
    l[210] = ld[210] * id[30];
    ld[226] = ld[226] - l[211] * ld[180] - l[212] * ld[181] - l[213] * ld[182] - l[214] * ld[183] - l[215] * ld[184]
        - l[216] * ld[185] - l[217] * ld[186] - l[218] * ld[187] - l[219] * ld[188] - l[220] * ld[189]
        - l[221] * ld[190] - l[222] * ld[191] - l[223] * ld[192] - l[224] * ld[193] - l[225] * ld[194];
    l[226] = ld[226] * id[30];
    ld[243] = ld[243] - l[228] * ld[180] - l[229] * ld[181] - l[230] * ld[182] - l[231] * ld[183] - l[232] * ld[184]
        - l[233] * ld[185] - l[234] * ld[186] - l[235] * ld[187] - l[236] * ld[188] - l[237] * ld[189]
        - l[238] * ld[190] - l[239] * ld[191] - l[240] * ld[192] - l[241] * ld[193] - l[242] * ld[194];
    l[243] = ld[243] * id[30];
    /* column 31 */
    d = a[31] - l[195] * ld[195] - l[196] * ld[196] - l[197] * ld[197] - l[198] * ld[198] - l[199] * ld[199]
        - l[200] * ld[200] - l[201] * ld[201] - l[202] * ld[202] - l[203] * ld[203] - l[204] * ld[204]
        - l[205] * ld[205] - l[206] * ld[206] - l[207] * ld[207] - l[208] * ld[208] - l[209] * ld[209]
        - l[210] * ld[210];
    id[31] = 1 / d;
    ld[227] = ld[227] - l[211] * ld[195] - l[212] * ld[196] - l[213] * ld[197] - l[214] * ld[198] - l[215] * ld[199]
        - l[216] * ld[200] - l[217] * ld[201] - l[218] * ld[202] - l[219] * ld[203] - l[220] * ld[204]
        - l[221] * ld[205] - l[222] * ld[206] - l[223] * ld[207] - l[224] * ld[208] - l[225] * ld[209]
        - l[226] * ld[210];
    l[227] = ld[227] * id[31];
    ld[244] = ld[244] - l[228] * ld[195] - l[229] * ld[196] - l[230] * ld[197] - l[231] * ld[198] - l[232] * ld[199]
        - l[233] * ld[200] - l[234] * ld[201] - l[235] * ld[202] - l[236] * ld[203] - l[237] * ld[204]
        - l[238] * ld[205] - l[239] * ld[206] - l[240] * ld[207] - l[241] * ld[208] - l[242] * ld[209]
        - l[243] * ld[210];
    l[244] = ld[244] * id[31];
    /* column 32 */
    d = a[32] - l[211] * ld[211] - l[212] * ld[212] - l[213] * ld[213] - l[214] * ld[214] - l[215] * ld[215]
        - l[216] * ld[216] - l[217] * ld[217] - l[218] * ld[218] - l[219] * ld[219] - l[220] * ld[220]
        - l[221] * ld[221] - l[222] * ld[222] - l[223] * ld[223] - l[224] * ld[224] - l[225] * ld[225]
        - l[226] * ld[226] - l[227] * ld[227];
    id[32] = 1 / d;
    ld[245] = ld[245] - l[228] * ld[211] - l[229] * ld[212] - l[230] * ld[213] - l[231] * ld[214] - l[232] * ld[215]
        - l[233] * ld[216] - l[234] * ld[217] - l[235] * ld[218] - l[236] * ld[219] - l[237] * ld[220]
        - l[238] * ld[221] - l[239] * ld[222] - l[240] * ld[223] - l[241] * ld[224] - l[242] * ld[225]
        - l[243] * ld[226] - l[244] * ld[227];
    l[245] = ld[245] * id[32];
    /* column 33 */
    d = a[33] - l[228] * ld[228] - l[229] * ld[229] - l[230] * ld[230] - l[231] * ld[231] - l[232] * ld[232]
        - l[233] * ld[233] - l[234] * ld[234] - l[235] * ld[235] - l[236] * ld[236] - l[237] * ld[237]
        - l[238] * ld[238] - l[239] * ld[239] - l[240] * ld[240] - l[241] * ld[241] - l[242] * ld[242]
        - l[243] * ld[243] - l[244] * ld[244] - l[245] * ld[245];
    id[33] = 1 / d;
    /* L y = b */
    y[0] = b[0];
    y[1] = b[1] - l[0] * y[0];
    y[2] = b[2] - l[1] * y[0] - l[2] * y[1];
    y[3] = b[3] - l[3] * y[0] - l[4] * y[1] - l[5] * y[2];
    y[4] = b[4] - l[6] * y[0] - l[7] * y[1] - l[8] * y[2] - l[9] * y[3];
    y[5] = b[5] - l[10] * y[0] - l[11] * y[1] - l[12] * y[2] - l[13] * y[3] - l[14] * y[4];
    y[6] = b[6] - l[15] * y[0] - l[16] * y[1] - l[17] * y[2] - l[18] * y[3] - l[19] * y[4] - l[20] * y[5];
    y[7] = b[7] - l[21] * y[0] - l[22] * y[1] - l[23] * y[2] - l[24] * y[3] - l[25] * y[4] - l[26] * y[5]
        - l[27] * y[6];
    y[8] = b[8] - l[28] * y[0] - l[29] * y[1] - l[30] * y[2] - l[31] * y[3] - l[32] * y[4] - l[33] * y[5]
        - l[34] * y[6] - l[35] * y[7];
    y[9] = b[9] - l[36] * y[0] - l[37] * y[1] - l[38] * y[2] - l[39] * y[3] - l[40] * y[4] - l[41] * y[5]
        - l[42] * y[6] - l[43] * y[7] - l[44] * y[8];
    y[10] = b[10];
    y[11] = b[11] - l[45] * y[10];
    y[12] = b[12] - l[46] * y[10] - l[47] * y[11];
    y[13] = b[13] - l[48] * y[10] - l[49] * y[11] - l[50] * y[12];
    y[14] = b[14] - l[51] * y[10] - l[52] * y[11] - l[53] * y[12] - l[54] * y[13];
    y[15] = b[15];
    y[16] = b[16] - l[55] * y[15];
    y[17] = b[17] - l[56] * y[15] - l[57] * y[16];
    y[18] = b[18] - l[58] * y[15] - l[59] * y[16] - l[60] * y[17];
    y[19] = b[19] - l[61] * y[15] - l[62] * y[16] - l[63] * y[17] - l[64] * y[18];
    y[20] = b[20] - l[65] * y[0] - l[66] * y[1] - l[67] * y[2] - l[68] * y[3] - l[69] * y[4] - l[70] * y[5]
        - l[71] * y[6] - l[72] * y[7] - l[73] * y[8] - l[74] * y[9];
    y[21] = b[21] - l[75] * y[0] - l[76] * y[1] - l[77] * y[2] - l[78] * y[3] - l[79] * y[4] - l[80] * y[5]
        - l[81] * y[6] - l[82] * y[7] - l[83] * y[8] - l[84] * y[9] - l[85] * y[20];
    y[22] = b[22] - l[86] * y[0] - l[87] * y[1] - l[88] * y[2] - l[89] * y[3] - l[90] * y[4] - l[91] * y[5]
        - l[92] * y[6] - l[93] * y[7] - l[94] * y[8] - l[95] * y[9] - l[96] * y[20] - l[97] * y[21];
    y[23] = b[23] - l[98] * y[0] - l[99] * y[1] - l[100] * y[2] - l[101] * y[3] - l[102] * y[4] - l[103] * y[5]
        - l[104] * y[6] - l[105] * y[7] - l[106] * y[8] - l[107] * y[9] - l[108] * y[20] - l[109] * y[21]
        - l[110] * y[22];
    y[24] = b[24] - l[111] * y[10] - l[112] * y[11] - l[113] * y[12] - l[114] * y[13] - l[115] * y[14] - l[116] * y[20]
        - l[117] * y[21] - l[118] * y[22] - l[119] * y[23];
    y[25] = b[25] - l[120] * y[10] - l[121] * y[11] - l[122] * y[12] - l[123] * y[13] - l[124] * y[14] - l[125] * y[20]
        - l[126] * y[21] - l[127] * y[22] - l[128] * y[23] - l[129] * y[24];
    y[26] = b[26] - l[130] * y[10] - l[131] * y[11] - l[132] * y[12] - l[133] * y[13] - l[134] * y[14] - l[135] * y[20]
        - l[136] * y[21] - l[137] * y[22] - l[138] * y[23] - l[139] * y[24] - l[140] * y[25];
    y[27] = b[27] - l[141] * y[10] - l[142] * y[11] - l[143] * y[12] - l[144] * y[13] - l[145] * y[14] - l[146] * y[20]
        - l[147] * y[21] - l[148] * y[22] - l[149] * y[23] - l[150] * y[24] - l[151] * y[25] - l[152] * y[26];
    y[28] = b[28] - l[153] * y[10] - l[154] * y[11] - l[155] * y[12] - l[156] * y[13] - l[157] * y[14] - l[158] * y[20]
        - l[159] * y[21] - l[160] * y[22] - l[161] * y[23] - l[162] * y[24] - l[163] * y[25] - l[164] * y[26]
        - l[165] * y[27];
    y[29] = b[29] - l[166] * y[15] - l[167] * y[16] - l[168] * y[17] - l[169] * y[18] - l[170] * y[19] - l[171] * y[20]
        - l[172] * y[21] - l[173] * y[22] - l[174] * y[23] - l[175] * y[24] - l[176] * y[25] - l[177] * y[26]
        - l[178] * y[27] - l[179] * y[28];
    y[30] = b[30] - l[180] * y[15] - l[181] * y[16] - l[182] * y[17] - l[183] * y[18] - l[184] * y[19] - l[185] * y[20]
        - l[186] * y[21] - l[187] * y[22] - l[188] * y[23] - l[189] * y[24] - l[190] * y[25] - l[191] * y[26]
        - l[192] * y[27] - l[193] * y[28] - l[194] * y[29];
    y[31] = b[31] - l[195] * y[15] - l[196] * y[16] - l[197] * y[17] - l[198] * y[18] - l[199] * y[19] - l[200] * y[20]
        - l[201] * y[21] - l[202] * y[22] - l[203] * y[23] - l[204] * y[24] - l[205] * y[25] - l[206] * y[26]
        - l[207] * y[27] - l[208] * y[28] - l[209] * y[29] - l[210] * y[30];
    y[32] = b[32] - l[211] * y[15] - l[212] * y[16] - l[213] * y[17] - l[214] * y[18] - l[215] * y[19] - l[216] * y[20]
        - l[217] * y[21] - l[218] * y[22] - l[219] * y[23] - l[220] * y[24] - l[221] * y[25] - l[222] * y[26]
        - l[223] * y[27] - l[224] * y[28] - l[225] * y[29] - l[226] * y[30] - l[227] * y[31];
    y[33] = b[33] - l[228] * y[15] - l[229] * y[16] - l[230] * y[17] - l[231] * y[18] - l[232] * y[19] - l[233] * y[20]
        - l[234] * y[21] - l[235] * y[22] - l[236] * y[23] - l[237] * y[24] - l[238] * y[25] - l[239] * y[26]
        - l[240] * y[27] - l[241] * y[28] - l[242] * y[29] - l[243] * y[30] - l[244] * y[31] - l[245] * y[32];
    /* y / D */
    y[0] *= id[0];
    y[1] *= id[1];
    y[2] *= id[2];
    y[3] *= id[3];
    y[4] *= id[4];
    y[5] *= id[5];
    y[6] *= id[6];
    y[7] *= id[7];
    y[8] *= id[8];
    y[9] *= id[9];
    y[10] *= id[10];
    y[11] *= id[11];
    y[12] *= id[12];
    y[13] *= id[13];
    y[14] *= id[14];
    y[15] *= id[15];
    y[16] *= id[16];
    y[17] *= id[17];
    y[18] *= id[18];
    y[19] *= id[19];
    y[20] *= id[20];
    y[21] *= id[21];
    y[22] *= id[22];
    y[23] *= id[23];
    y[24] *= id[24];
    y[25] *= id[25];
    y[26] *= id[26];
    y[27] *= id[27];
    y[28] *= id[28];
    y[29] *= id[29];
    y[30] *= id[30];
    y[31] *= id[31];
    y[32] *= id[32];
    y[33] *= id[33];
    /* L^T lambda = y / D, from the last row up */
    y[32] = y[32] - l[245] * y[33];
    y[31] = y[31] - l[227] * y[32] - l[244] * y[33];
    y[30] = y[30] - l[210] * y[31] - l[226] * y[32] - l[243] * y[33];
    y[29] = y[29] - l[194] * y[30] - l[209] * y[31] - l[225] * y[32] - l[242] * y[33];
    y[28] = y[28] - l[179] * y[29] - l[193] * y[30] - l[208] * y[31] - l[224] * y[32] - l[241] * y[33];
    y[27] = y[27] - l[165] * y[28] - l[178] * y[29] - l[192] * y[30] - l[207] * y[31] - l[223] * y[32] - l[240] * y[33];
    y[26] = y[26] - l[152] * y[27] - l[164] * y[28] - l[177] * y[29] - l[191] * y[30] - l[206] * y[31] - l[222] * y[32]
        - l[239] * y[33];
    y[25] = y[25] - l[140] * y[26] - l[151] * y[27] - l[163] * y[28] - l[176] * y[29] - l[190] * y[30] - l[205] * y[31]
        - l[221] * y[32] - l[238] * y[33];
    y[24] = y[24] - l[129] * y[25] - l[139] * y[26] - l[150] * y[27] - l[162] * y[28] - l[175] * y[29] - l[189] * y[30]
        - l[204] * y[31] - l[220] * y[32] - l[237] * y[33];
    y[23] = y[23] - l[119] * y[24] - l[128] * y[25] - l[138] * y[26] - l[149] * y[27] - l[161] * y[28] - l[174] * y[29]
        - l[188] * y[30] - l[203] * y[31] - l[219] * y[32] - l[236] * y[33];
    y[22] = y[22] - l[110] * y[23] - l[118] * y[24] - l[127] * y[25] - l[137] * y[26] - l[148] * y[27] - l[160] * y[28]
        - l[173] * y[29] - l[187] * y[30] - l[202] * y[31] - l[218] * y[32] - l[235] * y[33];
    y[21] = y[21] - l[97] * y[22] - l[109] * y[23] - l[117] * y[24] - l[126] * y[25] - l[136] * y[26] - l[147] * y[27]
        - l[159] * y[28] - l[172] * y[29] - l[186] * y[30] - l[201] * y[31] - l[217] * y[32] - l[234] * y[33];
    y[20] = y[20] - l[85] * y[21] - l[96] * y[22] - l[108] * y[23] - l[116] * y[24] - l[125] * y[25] - l[135] * y[26]
        - l[146] * y[27] - l[158] * y[28] - l[171] * y[29] - l[185] * y[30] - l[200] * y[31] - l[216] * y[32]
        - l[233] * y[33];
    y[19] = y[19] - l[170] * y[29] - l[184] * y[30] - l[199] * y[31] - l[215] * y[32] - l[232] * y[33];
    y[18] = y[18] - l[64] * y[19] - l[169] * y[29] - l[183] * y[30] - l[198] * y[31] - l[214] * y[32] - l[231] * y[33];
    y[17] = y[17] - l[60] * y[18] - l[63] * y[19] - l[168] * y[29] - l[182] * y[30] - l[197] * y[31] - l[213] * y[32]
        - l[230] * y[33];
    y[16] = y[16] - l[57] * y[17] - l[59] * y[18] - l[62] * y[19] - l[167] * y[29] - l[181] * y[30] - l[196] * y[31]
        - l[212] * y[32] - l[229] * y[33];
    y[15] = y[15] - l[55] * y[16] - l[56] * y[17] - l[58] * y[18] - l[61] * y[19] - l[166] * y[29] - l[180] * y[30]
        - l[195] * y[31] - l[211] * y[32] - l[228] * y[33];
    y[14] = y[14] - l[115] * y[24] - l[124] * y[25] - l[134] * y[26] - l[145] * y[27] - l[157] * y[28];
    y[13] = y[13] - l[54] * y[14] - l[114] * y[24] - l[123] * y[25] - l[133] * y[26] - l[144] * y[27] - l[156] * y[28];
    y[12] = y[12] - l[50] * y[13] - l[53] * y[14] - l[113] * y[24] - l[122] * y[25] - l[132] * y[26] - l[143] * y[27]
        - l[155] * y[28];
    y[11] = y[11] - l[47] * y[12] - l[49] * y[13] - l[52] * y[14] - l[112] * y[24] - l[121] * y[25] - l[131] * y[26]
        - l[142] * y[27] - l[154] * y[28];
    y[10] = y[10] - l[45] * y[11] - l[46] * y[12] - l[48] * y[13] - l[51] * y[14] - l[111] * y[24] - l[120] * y[25]
        - l[130] * y[26] - l[141] * y[27] - l[153] * y[28];
    y[9] = y[9] - l[74] * y[20] - l[84] * y[21] - l[95] * y[22] - l[107] * y[23];
    y[8] = y[8] - l[44] * y[9] - l[73] * y[20] - l[83] * y[21] - l[94] * y[22] - l[106] * y[23];
    y[7] = y[7] - l[35] * y[8] - l[43] * y[9] - l[72] * y[20] - l[82] * y[21] - l[93] * y[22] - l[105] * y[23];
    y[6] = y[6] - l[27] * y[7] - l[34] * y[8] - l[42] * y[9] - l[71] * y[20] - l[81] * y[21] - l[92] * y[22]
        - l[104] * y[23];
    y[5] = y[5] - l[20] * y[6] - l[26] * y[7] - l[33] * y[8] - l[41] * y[9] - l[70] * y[20] - l[80] * y[21]
        - l[91] * y[22] - l[103] * y[23];
    y[4] = y[4] - l[14] * y[5] - l[19] * y[6] - l[25] * y[7] - l[32] * y[8] - l[40] * y[9] - l[69] * y[20]
        - l[79] * y[21] - l[90] * y[22] - l[102] * y[23];
    y[3] = y[3] - l[9] * y[4] - l[13] * y[5] - l[18] * y[6] - l[24] * y[7] - l[31] * y[8] - l[39] * y[9]
        - l[68] * y[20] - l[78] * y[21] - l[89] * y[22] - l[101] * y[23];
    y[2] = y[2] - l[5] * y[3] - l[8] * y[4] - l[12] * y[5] - l[17] * y[6] - l[23] * y[7] - l[30] * y[8] - l[38] * y[9]
        - l[67] * y[20] - l[77] * y[21] - l[88] * y[22] - l[100] * y[23];
    y[1] = y[1] - l[2] * y[2] - l[4] * y[3] - l[7] * y[4] - l[11] * y[5] - l[16] * y[6] - l[22] * y[7] - l[29] * y[8]
        - l[37] * y[9] - l[66] * y[20] - l[76] * y[21] - l[87] * y[22] - l[99] * y[23];
    y[0] = y[0] - l[0] * y[1] - l[1] * y[2] - l[3] * y[3] - l[6] * y[4] - l[10] * y[5] - l[15] * y[6] - l[21] * y[7]
        - l[28] * y[8] - l[36] * y[9] - l[65] * y[20] - l[75] * y[21] - l[86] * y[22] - l[98] * y[23];
}

/* Pattern 2, first met with Rhez/2005Rhez/GT1/Greene/Greene_17.veh: 34 rows, 246 entries of L below the diagonal,
   256 + 124 assembly pairs. A live rear axle held to the body by a ball joint and one bar: the bodies of pattern 1,
   their rows in another order. */
static const unsigned short pattern2_pairs[380][3] = {
    {30, 30, 15}, {32, 30, 109}, {32, 32, 16}, {34, 30, 120}, {34, 32, 121}, {34, 34, 17}, {42, 30, 135}, {42, 32, 136},
    {42, 34, 137}, {42, 42, 21}, {48, 30, 150}, {48, 32, 151}, {48, 34, 152}, {48, 42, 153}, {48, 48, 24},
    {50, 30, 159}, {50, 32, 160}, {50, 34, 161}, {50, 42, 162}, {50, 48, 163}, {50, 50, 25}, {52, 30, 169},
    {52, 32, 170}, {52, 34, 171}, {52, 42, 172}, {52, 48, 173}, {52, 50, 174}, {52, 52, 26}, {54, 30, 180},
    {54, 32, 181}, {54, 34, 182}, {54, 42, 183}, {54, 48, 184}, {54, 50, 185}, {54, 52, 186}, {54, 54, 27},
    {56, 30, 192}, {56, 32, 193}, {56, 34, 194}, {56, 42, 195}, {56, 48, 196}, {56, 50, 197}, {56, 52, 198},
    {56, 54, 199}, {56, 56, 28}, {58, 30, 200}, {58, 32, 201}, {58, 34, 202}, {58, 42, 206}, {58, 48, 209},
    {58, 50, 210}, {58, 52, 211}, {58, 54, 212}, {58, 56, 213}, {58, 58, 29}, {60, 30, 214}, {60, 32, 215},
    {60, 34, 216}, {60, 42, 220}, {60, 48, 223}, {60, 50, 224}, {60, 52, 225}, {60, 54, 226}, {60, 56, 227},
    {60, 58, 228}, {60, 60, 30}, {62, 30, 229}, {62, 32, 230}, {62, 34, 231}, {62, 42, 235}, {62, 48, 238},
    {62, 50, 239}, {62, 52, 240}, {62, 54, 241}, {62, 56, 242}, {62, 58, 243}, {62, 60, 244}, {62, 62, 31},
    {64, 30, 245}, {64, 32, 246}, {64, 34, 247}, {64, 42, 251}, {64, 48, 254}, {64, 50, 255}, {64, 52, 256},
    {64, 54, 257}, {64, 56, 258}, {64, 58, 259}, {64, 60, 260}, {64, 62, 261}, {64, 64, 32}, {66, 30, 262},
    {66, 32, 263}, {66, 34, 264}, {66, 42, 268}, {66, 48, 271}, {66, 50, 272}, {66, 52, 273}, {66, 54, 274},
    {66, 56, 275}, {66, 58, 276}, {66, 60, 277}, {66, 62, 278}, {66, 64, 279}, {66, 66, 33}, {21, 21, 10}, {23, 21, 79},
    {23, 23, 11}, {25, 21, 80}, {25, 23, 81}, {25, 25, 12}, {49, 21, 145}, {49, 23, 146}, {49, 25, 147}, {49, 49, 24},
    {51, 21, 154}, {51, 23, 155}, {51, 25, 156}, {51, 49, 163}, {51, 51, 25}, {53, 21, 164}, {53, 23, 165},
    {53, 25, 166}, {53, 49, 173}, {53, 51, 174}, {53, 53, 26}, {55, 21, 175}, {55, 23, 176}, {55, 25, 177},
    {55, 49, 184}, {55, 51, 185}, {55, 53, 186}, {55, 55, 27}, {57, 21, 187}, {57, 23, 188}, {57, 25, 189},
    {57, 49, 196}, {57, 51, 197}, {57, 53, 198}, {57, 55, 199}, {57, 57, 28}, {37, 37, 18}, {39, 37, 122}, {39, 39, 19},
    {41, 37, 123}, {41, 39, 124}, {41, 41, 20}, {59, 37, 203}, {59, 39, 204}, {59, 41, 205}, {59, 59, 29},
    {61, 37, 217}, {61, 39, 218}, {61, 41, 219}, {61, 59, 228}, {61, 61, 30}, {63, 37, 232}, {63, 39, 233},
    {63, 41, 234}, {63, 59, 243}, {63, 61, 244}, {63, 63, 31}, {65, 37, 248}, {65, 39, 249}, {65, 41, 250},
    {65, 59, 259}, {65, 61, 260}, {65, 63, 261}, {65, 65, 32}, {67, 37, 265}, {67, 39, 266}, {67, 41, 267},
    {67, 59, 276}, {67, 61, 277}, {67, 63, 278}, {67, 65, 279}, {67, 67, 33}, {20, 20, 10}, {22, 20, 79}, {22, 22, 11},
    {24, 20, 80}, {24, 22, 81}, {24, 24, 12}, {36, 36, 18}, {38, 36, 122}, {38, 38, 19}, {40, 36, 123}, {40, 38, 124},
    {40, 40, 20}, {1, 1, 0}, {3, 1, 34}, {3, 3, 1}, {5, 1, 35}, {5, 3, 36}, {5, 5, 2}, {7, 1, 37}, {7, 3, 38},
    {7, 5, 39}, {7, 7, 3}, {9, 1, 40}, {9, 3, 41}, {9, 5, 42}, {9, 7, 43}, {9, 9, 4}, {11, 1, 44}, {11, 3, 45},
    {11, 5, 46}, {11, 7, 47}, {11, 9, 48}, {11, 11, 5}, {31, 1, 89}, {31, 3, 90}, {31, 5, 91}, {31, 7, 92}, {31, 9, 93},
    {31, 11, 94}, {31, 31, 15}, {33, 1, 99}, {33, 3, 100}, {33, 5, 101}, {33, 7, 102}, {33, 9, 103}, {33, 11, 104},
    {33, 31, 109}, {33, 33, 16}, {35, 1, 110}, {35, 3, 111}, {35, 5, 112}, {35, 7, 113}, {35, 9, 114}, {35, 11, 115},
    {35, 31, 120}, {35, 33, 121}, {35, 35, 17}, {43, 1, 125}, {43, 3, 126}, {43, 5, 127}, {43, 7, 128}, {43, 9, 129},
    {43, 11, 130}, {43, 31, 135}, {43, 33, 136}, {43, 35, 137}, {43, 43, 21}, {0, 0, 0}, {2, 0, 34}, {2, 2, 1},
    {4, 0, 35}, {4, 2, 36}, {4, 4, 2}, {6, 6, 3}, {8, 6, 43}, {8, 8, 4}, {10, 6, 47}, {10, 8, 48}, {10, 10, 5},
    {27, 21, 82}, {27, 23, 83}, {27, 25, 84}, {27, 27, 13}, {29, 21, 85}, {29, 23, 86}, {29, 25, 87}, {29, 27, 88},
    {29, 29, 14}, {49, 27, 148}, {49, 29, 149}, {51, 27, 157}, {51, 29, 158}, {53, 27, 167}, {53, 29, 168},
    {55, 27, 178}, {55, 29, 179}, {57, 27, 190}, {57, 29, 191}, {45, 37, 138}, {45, 39, 139}, {45, 41, 140},
    {45, 45, 22}, {47, 37, 141}, {47, 39, 142}, {47, 41, 143}, {47, 45, 144}, {47, 47, 23}, {59, 45, 207},
    {59, 47, 208}, {61, 45, 221}, {61, 47, 222}, {63, 45, 236}, {63, 47, 237}, {65, 45, 252}, {65, 47, 253},
    {67, 45, 269}, {67, 47, 270}, {26, 20, 82}, {26, 22, 83}, {26, 24, 84}, {26, 26, 13}, {28, 20, 85}, {28, 22, 86},
    {28, 24, 87}, {28, 26, 88}, {28, 28, 14}, {44, 36, 138}, {44, 38, 139}, {44, 40, 140}, {44, 44, 22}, {46, 36, 141},
    {46, 38, 142}, {46, 40, 143}, {46, 44, 144}, {46, 46, 23}, {13, 1, 49}, {13, 3, 50}, {13, 5, 51}, {13, 7, 52},
    {13, 9, 53}, {13, 11, 54}, {13, 13, 6}, {15, 1, 55}, {15, 3, 56}, {15, 5, 57}, {15, 7, 58}, {15, 9, 59},
    {15, 11, 60}, {15, 13, 61}, {15, 15, 7}, {17, 1, 62}, {17, 3, 63}, {17, 5, 64}, {17, 7, 65}, {17, 9, 66},
    {17, 11, 67}, {17, 13, 68}, {17, 15, 69}, {17, 17, 8}, {19, 1, 70}, {19, 3, 71}, {19, 5, 72}, {19, 7, 73},
    {19, 9, 74}, {19, 11, 75}, {19, 13, 76}, {19, 15, 77}, {19, 17, 78}, {19, 19, 9}, {31, 13, 95}, {31, 15, 96},
    {31, 17, 97}, {31, 19, 98}, {33, 13, 105}, {33, 15, 106}, {33, 17, 107}, {33, 19, 108}, {35, 13, 116},
    {35, 15, 117}, {35, 17, 118}, {35, 19, 119}, {43, 13, 131}, {43, 15, 132}, {43, 17, 133}, {43, 19, 134},
    {12, 0, 49}, {12, 2, 50}, {12, 4, 51}, {12, 12, 6}, {14, 0, 55}, {14, 2, 56}, {14, 4, 57}, {14, 12, 61},
    {14, 14, 7}, {16, 6, 65}, {16, 8, 66}, {16, 10, 67}, {16, 16, 8}, {18, 6, 73}, {18, 8, 74}, {18, 10, 75},
    {18, 16, 78}, {18, 18, 9}
};

/* Pattern 2's A = J M^-1 J^T: a[0..34) the diagonal, a[34..280) the entries below it; each pair of slots on one
   body adds its product, in the pairs' order. */
static void pattern2_assemble(MbSys *s) {
    mbreal *a = s->a;
    memset(a, 0, sizeof(mbreal) * 280);
    /* body 0 */
    a[15] += pair_product(s, 30, 30);
    a[109] += pair_product(s, 32, 30);
    a[16] += pair_product(s, 32, 32);
    a[120] += pair_product(s, 34, 30);
    a[121] += pair_product(s, 34, 32);
    a[17] += pair_product(s, 34, 34);
    a[135] += pair_product(s, 42, 30);
    a[136] += pair_product(s, 42, 32);
    a[137] += pair_product(s, 42, 34);
    a[21] += pair_product(s, 42, 42);
    a[150] += pair_product(s, 48, 30);
    a[151] += pair_product(s, 48, 32);
    a[152] += pair_product(s, 48, 34);
    a[153] += pair_product(s, 48, 42);
    a[24] += pair_product(s, 48, 48);
    a[159] += pair_product(s, 50, 30);
    a[160] += pair_product(s, 50, 32);
    a[161] += pair_product(s, 50, 34);
    a[162] += pair_product(s, 50, 42);
    a[163] += pair_product(s, 50, 48);
    a[25] += pair_product(s, 50, 50);
    a[169] += pair_product(s, 52, 30);
    a[170] += pair_product(s, 52, 32);
    a[171] += pair_product(s, 52, 34);
    a[172] += pair_product(s, 52, 42);
    a[173] += pair_product(s, 52, 48);
    a[174] += pair_product(s, 52, 50);
    a[26] += pair_product(s, 52, 52);
    a[180] += pair_product(s, 54, 30);
    a[181] += pair_product(s, 54, 32);
    a[182] += pair_product(s, 54, 34);
    a[183] += pair_product(s, 54, 42);
    a[184] += pair_product(s, 54, 48);
    a[185] += pair_product(s, 54, 50);
    a[186] += pair_product(s, 54, 52);
    a[27] += pair_product(s, 54, 54);
    a[192] += pair_product(s, 56, 30);
    a[193] += pair_product(s, 56, 32);
    a[194] += pair_product(s, 56, 34);
    a[195] += pair_product(s, 56, 42);
    a[196] += pair_product(s, 56, 48);
    a[197] += pair_product(s, 56, 50);
    a[198] += pair_product(s, 56, 52);
    a[199] += pair_product(s, 56, 54);
    a[28] += pair_product(s, 56, 56);
    a[200] += pair_product(s, 58, 30);
    a[201] += pair_product(s, 58, 32);
    a[202] += pair_product(s, 58, 34);
    a[206] += pair_product(s, 58, 42);
    a[209] += pair_product(s, 58, 48);
    a[210] += pair_product(s, 58, 50);
    a[211] += pair_product(s, 58, 52);
    a[212] += pair_product(s, 58, 54);
    a[213] += pair_product(s, 58, 56);
    a[29] += pair_product(s, 58, 58);
    a[214] += pair_product(s, 60, 30);
    a[215] += pair_product(s, 60, 32);
    a[216] += pair_product(s, 60, 34);
    a[220] += pair_product(s, 60, 42);
    a[223] += pair_product(s, 60, 48);
    a[224] += pair_product(s, 60, 50);
    a[225] += pair_product(s, 60, 52);
    a[226] += pair_product(s, 60, 54);
    a[227] += pair_product(s, 60, 56);
    a[228] += pair_product(s, 60, 58);
    a[30] += pair_product(s, 60, 60);
    a[229] += pair_product(s, 62, 30);
    a[230] += pair_product(s, 62, 32);
    a[231] += pair_product(s, 62, 34);
    a[235] += pair_product(s, 62, 42);
    a[238] += pair_product(s, 62, 48);
    a[239] += pair_product(s, 62, 50);
    a[240] += pair_product(s, 62, 52);
    a[241] += pair_product(s, 62, 54);
    a[242] += pair_product(s, 62, 56);
    a[243] += pair_product(s, 62, 58);
    a[244] += pair_product(s, 62, 60);
    a[31] += pair_product(s, 62, 62);
    a[245] += pair_product(s, 64, 30);
    a[246] += pair_product(s, 64, 32);
    a[247] += pair_product(s, 64, 34);
    a[251] += pair_product(s, 64, 42);
    a[254] += pair_product(s, 64, 48);
    a[255] += pair_product(s, 64, 50);
    a[256] += pair_product(s, 64, 52);
    a[257] += pair_product(s, 64, 54);
    a[258] += pair_product(s, 64, 56);
    a[259] += pair_product(s, 64, 58);
    a[260] += pair_product(s, 64, 60);
    a[261] += pair_product(s, 64, 62);
    a[32] += pair_product(s, 64, 64);
    a[262] += pair_product(s, 66, 30);
    a[263] += pair_product(s, 66, 32);
    a[264] += pair_product(s, 66, 34);
    a[268] += pair_product(s, 66, 42);
    a[271] += pair_product(s, 66, 48);
    a[272] += pair_product(s, 66, 50);
    a[273] += pair_product(s, 66, 52);
    a[274] += pair_product(s, 66, 54);
    a[275] += pair_product(s, 66, 56);
    a[276] += pair_product(s, 66, 58);
    a[277] += pair_product(s, 66, 60);
    a[278] += pair_product(s, 66, 62);
    a[279] += pair_product(s, 66, 64);
    a[33] += pair_product(s, 66, 66);
    /* body 1 */
    a[10] += pair_product(s, 21, 21);
    a[79] += pair_product(s, 23, 21);
    a[11] += pair_product(s, 23, 23);
    a[80] += pair_product(s, 25, 21);
    a[81] += pair_product(s, 25, 23);
    a[12] += pair_product(s, 25, 25);
    a[145] += pair_product(s, 49, 21);
    a[146] += pair_product(s, 49, 23);
    a[147] += pair_product(s, 49, 25);
    a[24] += pair_product(s, 49, 49);
    a[154] += pair_product(s, 51, 21);
    a[155] += pair_product(s, 51, 23);
    a[156] += pair_product(s, 51, 25);
    a[163] += pair_product(s, 51, 49);
    a[25] += pair_product(s, 51, 51);
    a[164] += pair_product(s, 53, 21);
    a[165] += pair_product(s, 53, 23);
    a[166] += pair_product(s, 53, 25);
    a[173] += pair_product(s, 53, 49);
    a[174] += pair_product(s, 53, 51);
    a[26] += pair_product(s, 53, 53);
    a[175] += pair_product(s, 55, 21);
    a[176] += pair_product(s, 55, 23);
    a[177] += pair_product(s, 55, 25);
    a[184] += pair_product(s, 55, 49);
    a[185] += pair_product(s, 55, 51);
    a[186] += pair_product(s, 55, 53);
    a[27] += pair_product(s, 55, 55);
    a[187] += pair_product(s, 57, 21);
    a[188] += pair_product(s, 57, 23);
    a[189] += pair_product(s, 57, 25);
    a[196] += pair_product(s, 57, 49);
    a[197] += pair_product(s, 57, 51);
    a[198] += pair_product(s, 57, 53);
    a[199] += pair_product(s, 57, 55);
    a[28] += pair_product(s, 57, 57);
    /* body 2 */
    a[18] += pair_product(s, 37, 37);
    a[122] += pair_product(s, 39, 37);
    a[19] += pair_product(s, 39, 39);
    a[123] += pair_product(s, 41, 37);
    a[124] += pair_product(s, 41, 39);
    a[20] += pair_product(s, 41, 41);
    a[203] += pair_product(s, 59, 37);
    a[204] += pair_product(s, 59, 39);
    a[205] += pair_product(s, 59, 41);
    a[29] += pair_product(s, 59, 59);
    a[217] += pair_product(s, 61, 37);
    a[218] += pair_product(s, 61, 39);
    a[219] += pair_product(s, 61, 41);
    a[228] += pair_product(s, 61, 59);
    a[30] += pair_product(s, 61, 61);
    a[232] += pair_product(s, 63, 37);
    a[233] += pair_product(s, 63, 39);
    a[234] += pair_product(s, 63, 41);
    a[243] += pair_product(s, 63, 59);
    a[244] += pair_product(s, 63, 61);
    a[31] += pair_product(s, 63, 63);
    a[248] += pair_product(s, 65, 37);
    a[249] += pair_product(s, 65, 39);
    a[250] += pair_product(s, 65, 41);
    a[259] += pair_product(s, 65, 59);
    a[260] += pair_product(s, 65, 61);
    a[261] += pair_product(s, 65, 63);
    a[32] += pair_product(s, 65, 65);
    a[265] += pair_product(s, 67, 37);
    a[266] += pair_product(s, 67, 39);
    a[267] += pair_product(s, 67, 41);
    a[276] += pair_product(s, 67, 59);
    a[277] += pair_product(s, 67, 61);
    a[278] += pair_product(s, 67, 63);
    a[279] += pair_product(s, 67, 65);
    a[33] += pair_product(s, 67, 67);
    /* body 3 */
    a[10] += pair_product(s, 20, 20);
    a[79] += pair_product(s, 22, 20);
    a[11] += pair_product(s, 22, 22);
    a[80] += pair_product(s, 24, 20);
    a[81] += pair_product(s, 24, 22);
    a[12] += pair_product(s, 24, 24);
    /* body 4 */
    a[18] += pair_product(s, 36, 36);
    a[122] += pair_product(s, 38, 36);
    a[19] += pair_product(s, 38, 38);
    a[123] += pair_product(s, 40, 36);
    a[124] += pair_product(s, 40, 38);
    a[20] += pair_product(s, 40, 40);
    /* body 5 */
    a[0] += pair_product(s, 1, 1);
    a[34] += pair_product(s, 3, 1);
    a[1] += pair_product(s, 3, 3);
    a[35] += pair_product(s, 5, 1);
    a[36] += pair_product(s, 5, 3);
    a[2] += pair_product(s, 5, 5);
    a[37] += pair_product(s, 7, 1);
    a[38] += pair_product(s, 7, 3);
    a[39] += pair_product(s, 7, 5);
    a[3] += pair_product(s, 7, 7);
    a[40] += pair_product(s, 9, 1);
    a[41] += pair_product(s, 9, 3);
    a[42] += pair_product(s, 9, 5);
    a[43] += pair_product(s, 9, 7);
    a[4] += pair_product(s, 9, 9);
    a[44] += pair_product(s, 11, 1);
    a[45] += pair_product(s, 11, 3);
    a[46] += pair_product(s, 11, 5);
    a[47] += pair_product(s, 11, 7);
    a[48] += pair_product(s, 11, 9);
    a[5] += pair_product(s, 11, 11);
    a[89] += pair_product(s, 31, 1);
    a[90] += pair_product(s, 31, 3);
    a[91] += pair_product(s, 31, 5);
    a[92] += pair_product(s, 31, 7);
    a[93] += pair_product(s, 31, 9);
    a[94] += pair_product(s, 31, 11);
    a[15] += pair_product(s, 31, 31);
    a[99] += pair_product(s, 33, 1);
    a[100] += pair_product(s, 33, 3);
    a[101] += pair_product(s, 33, 5);
    a[102] += pair_product(s, 33, 7);
    a[103] += pair_product(s, 33, 9);
    a[104] += pair_product(s, 33, 11);
    a[109] += pair_product(s, 33, 31);
    a[16] += pair_product(s, 33, 33);
    a[110] += pair_product(s, 35, 1);
    a[111] += pair_product(s, 35, 3);
    a[112] += pair_product(s, 35, 5);
    a[113] += pair_product(s, 35, 7);
    a[114] += pair_product(s, 35, 9);
    a[115] += pair_product(s, 35, 11);
    a[120] += pair_product(s, 35, 31);
    a[121] += pair_product(s, 35, 33);
    a[17] += pair_product(s, 35, 35);
    a[125] += pair_product(s, 43, 1);
    a[126] += pair_product(s, 43, 3);
    a[127] += pair_product(s, 43, 5);
    a[128] += pair_product(s, 43, 7);
    a[129] += pair_product(s, 43, 9);
    a[130] += pair_product(s, 43, 11);
    a[135] += pair_product(s, 43, 31);
    a[136] += pair_product(s, 43, 33);
    a[137] += pair_product(s, 43, 35);
    a[21] += pair_product(s, 43, 43);
    /* body 6 */
    a[0] += pair_product(s, 0, 0);
    a[34] += pair_product(s, 2, 0);
    a[1] += pair_product(s, 2, 2);
    a[35] += pair_product(s, 4, 0);
    a[36] += pair_product(s, 4, 2);
    a[2] += pair_product(s, 4, 4);
    /* body 7 */
    a[3] += pair_product(s, 6, 6);
    a[43] += pair_product(s, 8, 6);
    a[4] += pair_product(s, 8, 8);
    a[47] += pair_product(s, 10, 6);
    a[48] += pair_product(s, 10, 8);
    a[5] += pair_product(s, 10, 10);
    /* The pairs with a hinge's row, which has no linear part: their angular part only. */
    /* body 1 */
    a[82] += pair_product_angular(s, 27, 21);
    a[83] += pair_product_angular(s, 27, 23);
    a[84] += pair_product_angular(s, 27, 25);
    a[13] += pair_product_angular(s, 27, 27);
    a[85] += pair_product_angular(s, 29, 21);
    a[86] += pair_product_angular(s, 29, 23);
    a[87] += pair_product_angular(s, 29, 25);
    a[88] += pair_product_angular(s, 29, 27);
    a[14] += pair_product_angular(s, 29, 29);
    a[148] += pair_product_angular(s, 49, 27);
    a[149] += pair_product_angular(s, 49, 29);
    a[157] += pair_product_angular(s, 51, 27);
    a[158] += pair_product_angular(s, 51, 29);
    a[167] += pair_product_angular(s, 53, 27);
    a[168] += pair_product_angular(s, 53, 29);
    a[178] += pair_product_angular(s, 55, 27);
    a[179] += pair_product_angular(s, 55, 29);
    a[190] += pair_product_angular(s, 57, 27);
    a[191] += pair_product_angular(s, 57, 29);
    /* body 2 */
    a[138] += pair_product_angular(s, 45, 37);
    a[139] += pair_product_angular(s, 45, 39);
    a[140] += pair_product_angular(s, 45, 41);
    a[22] += pair_product_angular(s, 45, 45);
    a[141] += pair_product_angular(s, 47, 37);
    a[142] += pair_product_angular(s, 47, 39);
    a[143] += pair_product_angular(s, 47, 41);
    a[144] += pair_product_angular(s, 47, 45);
    a[23] += pair_product_angular(s, 47, 47);
    a[207] += pair_product_angular(s, 59, 45);
    a[208] += pair_product_angular(s, 59, 47);
    a[221] += pair_product_angular(s, 61, 45);
    a[222] += pair_product_angular(s, 61, 47);
    a[236] += pair_product_angular(s, 63, 45);
    a[237] += pair_product_angular(s, 63, 47);
    a[252] += pair_product_angular(s, 65, 45);
    a[253] += pair_product_angular(s, 65, 47);
    a[269] += pair_product_angular(s, 67, 45);
    a[270] += pair_product_angular(s, 67, 47);
    /* body 3 */
    a[82] += pair_product_angular(s, 26, 20);
    a[83] += pair_product_angular(s, 26, 22);
    a[84] += pair_product_angular(s, 26, 24);
    a[13] += pair_product_angular(s, 26, 26);
    a[85] += pair_product_angular(s, 28, 20);
    a[86] += pair_product_angular(s, 28, 22);
    a[87] += pair_product_angular(s, 28, 24);
    a[88] += pair_product_angular(s, 28, 26);
    a[14] += pair_product_angular(s, 28, 28);
    /* body 4 */
    a[138] += pair_product_angular(s, 44, 36);
    a[139] += pair_product_angular(s, 44, 38);
    a[140] += pair_product_angular(s, 44, 40);
    a[22] += pair_product_angular(s, 44, 44);
    a[141] += pair_product_angular(s, 46, 36);
    a[142] += pair_product_angular(s, 46, 38);
    a[143] += pair_product_angular(s, 46, 40);
    a[144] += pair_product_angular(s, 46, 44);
    a[23] += pair_product_angular(s, 46, 46);
    /* body 5 */
    a[49] += pair_product_angular(s, 13, 1);
    a[50] += pair_product_angular(s, 13, 3);
    a[51] += pair_product_angular(s, 13, 5);
    a[52] += pair_product_angular(s, 13, 7);
    a[53] += pair_product_angular(s, 13, 9);
    a[54] += pair_product_angular(s, 13, 11);
    a[6] += pair_product_angular(s, 13, 13);
    a[55] += pair_product_angular(s, 15, 1);
    a[56] += pair_product_angular(s, 15, 3);
    a[57] += pair_product_angular(s, 15, 5);
    a[58] += pair_product_angular(s, 15, 7);
    a[59] += pair_product_angular(s, 15, 9);
    a[60] += pair_product_angular(s, 15, 11);
    a[61] += pair_product_angular(s, 15, 13);
    a[7] += pair_product_angular(s, 15, 15);
    a[62] += pair_product_angular(s, 17, 1);
    a[63] += pair_product_angular(s, 17, 3);
    a[64] += pair_product_angular(s, 17, 5);
    a[65] += pair_product_angular(s, 17, 7);
    a[66] += pair_product_angular(s, 17, 9);
    a[67] += pair_product_angular(s, 17, 11);
    a[68] += pair_product_angular(s, 17, 13);
    a[69] += pair_product_angular(s, 17, 15);
    a[8] += pair_product_angular(s, 17, 17);
    a[70] += pair_product_angular(s, 19, 1);
    a[71] += pair_product_angular(s, 19, 3);
    a[72] += pair_product_angular(s, 19, 5);
    a[73] += pair_product_angular(s, 19, 7);
    a[74] += pair_product_angular(s, 19, 9);
    a[75] += pair_product_angular(s, 19, 11);
    a[76] += pair_product_angular(s, 19, 13);
    a[77] += pair_product_angular(s, 19, 15);
    a[78] += pair_product_angular(s, 19, 17);
    a[9] += pair_product_angular(s, 19, 19);
    a[95] += pair_product_angular(s, 31, 13);
    a[96] += pair_product_angular(s, 31, 15);
    a[97] += pair_product_angular(s, 31, 17);
    a[98] += pair_product_angular(s, 31, 19);
    a[105] += pair_product_angular(s, 33, 13);
    a[106] += pair_product_angular(s, 33, 15);
    a[107] += pair_product_angular(s, 33, 17);
    a[108] += pair_product_angular(s, 33, 19);
    a[116] += pair_product_angular(s, 35, 13);
    a[117] += pair_product_angular(s, 35, 15);
    a[118] += pair_product_angular(s, 35, 17);
    a[119] += pair_product_angular(s, 35, 19);
    a[131] += pair_product_angular(s, 43, 13);
    a[132] += pair_product_angular(s, 43, 15);
    a[133] += pair_product_angular(s, 43, 17);
    a[134] += pair_product_angular(s, 43, 19);
    /* body 6 */
    a[49] += pair_product_angular(s, 12, 0);
    a[50] += pair_product_angular(s, 12, 2);
    a[51] += pair_product_angular(s, 12, 4);
    a[6] += pair_product_angular(s, 12, 12);
    a[55] += pair_product_angular(s, 14, 0);
    a[56] += pair_product_angular(s, 14, 2);
    a[57] += pair_product_angular(s, 14, 4);
    a[61] += pair_product_angular(s, 14, 12);
    a[7] += pair_product_angular(s, 14, 14);
    /* body 7 */
    a[65] += pair_product_angular(s, 16, 6);
    a[66] += pair_product_angular(s, 16, 8);
    a[67] += pair_product_angular(s, 16, 10);
    a[8] += pair_product_angular(s, 16, 16);
    a[73] += pair_product_angular(s, 18, 6);
    a[74] += pair_product_angular(s, 18, 8);
    a[75] += pair_product_angular(s, 18, 10);
    a[78] += pair_product_angular(s, 18, 16);
    a[9] += pair_product_angular(s, 18, 18);
}

/* Pattern 2's A = L D L^T, column by column: D of the column and its inverse, then (L D) and L of each row
   below it. Then L y = b, y / D and L^T lambda = y / D (lambda in y). */
static void pattern2_factor_and_solve(MbSys *s) {
    /* a: A's diagonal; ld: its entries below the diagonal, which become those of L D; l: L's; id: 1 / D */
    mbreal *a = s->a, *ld = s->a + 34, *l = s->lv, *id = s->id, *y = s->lam;
    const mbreal *b = s->rhs;
    mbreal d;
    /* column 0 */
    d = a[0];
    id[0] = 1 / d;
    l[0] = ld[0] * id[0];
    l[1] = ld[1] * id[0];
    l[3] = ld[3] * id[0];
    l[6] = ld[6] * id[0];
    l[10] = ld[10] * id[0];
    l[15] = ld[15] * id[0];
    l[21] = ld[21] * id[0];
    l[28] = ld[28] * id[0];
    l[36] = ld[36] * id[0];
    l[55] = ld[55] * id[0];
    l[65] = ld[65] * id[0];
    l[76] = ld[76] * id[0];
    l[91] = ld[91] * id[0];
    /* column 1 */
    d = a[1] - l[0] * ld[0];
    id[1] = 1 / d;
    ld[2] = ld[2] - l[1] * ld[0];
    l[2] = ld[2] * id[1];
    ld[4] = ld[4] - l[3] * ld[0];
    l[4] = ld[4] * id[1];
    ld[7] = ld[7] - l[6] * ld[0];
    l[7] = ld[7] * id[1];
    ld[11] = ld[11] - l[10] * ld[0];
    l[11] = ld[11] * id[1];
    ld[16] = ld[16] - l[15] * ld[0];
    l[16] = ld[16] * id[1];
    ld[22] = ld[22] - l[21] * ld[0];
    l[22] = ld[22] * id[1];
    ld[29] = ld[29] - l[28] * ld[0];
    l[29] = ld[29] * id[1];
    ld[37] = ld[37] - l[36] * ld[0];
    l[37] = ld[37] * id[1];
    ld[56] = ld[56] - l[55] * ld[0];
    l[56] = ld[56] * id[1];
    ld[66] = ld[66] - l[65] * ld[0];
    l[66] = ld[66] * id[1];
    ld[77] = ld[77] - l[76] * ld[0];
    l[77] = ld[77] * id[1];
    ld[92] = ld[92] - l[91] * ld[0];
    l[92] = ld[92] * id[1];
    /* column 2 */
    d = a[2] - l[1] * ld[1] - l[2] * ld[2];
    id[2] = 1 / d;
    ld[5] = ld[5] - l[3] * ld[1] - l[4] * ld[2];
    l[5] = ld[5] * id[2];
    ld[8] = ld[8] - l[6] * ld[1] - l[7] * ld[2];
    l[8] = ld[8] * id[2];
    ld[12] = ld[12] - l[10] * ld[1] - l[11] * ld[2];
    l[12] = ld[12] * id[2];
    ld[17] = ld[17] - l[15] * ld[1] - l[16] * ld[2];
    l[17] = ld[17] * id[2];
    ld[23] = ld[23] - l[21] * ld[1] - l[22] * ld[2];
    l[23] = ld[23] * id[2];
    ld[30] = ld[30] - l[28] * ld[1] - l[29] * ld[2];
    l[30] = ld[30] * id[2];
    ld[38] = ld[38] - l[36] * ld[1] - l[37] * ld[2];
    l[38] = ld[38] * id[2];
    ld[57] = ld[57] - l[55] * ld[1] - l[56] * ld[2];
    l[57] = ld[57] * id[2];
    ld[67] = ld[67] - l[65] * ld[1] - l[66] * ld[2];
    l[67] = ld[67] * id[2];
    ld[78] = ld[78] - l[76] * ld[1] - l[77] * ld[2];
    l[78] = ld[78] * id[2];
    ld[93] = ld[93] - l[91] * ld[1] - l[92] * ld[2];
    l[93] = ld[93] * id[2];
    /* column 3 */
    d = a[3] - l[3] * ld[3] - l[4] * ld[4] - l[5] * ld[5];
    id[3] = 1 / d;
    ld[9] = ld[9] - l[6] * ld[3] - l[7] * ld[4] - l[8] * ld[5];
    l[9] = ld[9] * id[3];
    ld[13] = ld[13] - l[10] * ld[3] - l[11] * ld[4] - l[12] * ld[5];
    l[13] = ld[13] * id[3];
    ld[18] = ld[18] - l[15] * ld[3] - l[16] * ld[4] - l[17] * ld[5];
    l[18] = ld[18] * id[3];
    ld[24] = ld[24] - l[21] * ld[3] - l[22] * ld[4] - l[23] * ld[5];
    l[24] = ld[24] * id[3];
    ld[31] = ld[31] - l[28] * ld[3] - l[29] * ld[4] - l[30] * ld[5];
    l[31] = ld[31] * id[3];
    ld[39] = ld[39] - l[36] * ld[3] - l[37] * ld[4] - l[38] * ld[5];
    l[39] = ld[39] * id[3];
    ld[58] = ld[58] - l[55] * ld[3] - l[56] * ld[4] - l[57] * ld[5];
    l[58] = ld[58] * id[3];
    ld[68] = ld[68] - l[65] * ld[3] - l[66] * ld[4] - l[67] * ld[5];
    l[68] = ld[68] * id[3];
    ld[79] = ld[79] - l[76] * ld[3] - l[77] * ld[4] - l[78] * ld[5];
    l[79] = ld[79] * id[3];
    ld[94] = ld[94] - l[91] * ld[3] - l[92] * ld[4] - l[93] * ld[5];
    l[94] = ld[94] * id[3];
    /* column 4 */
    d = a[4] - l[6] * ld[6] - l[7] * ld[7] - l[8] * ld[8] - l[9] * ld[9];
    id[4] = 1 / d;
    ld[14] = ld[14] - l[10] * ld[6] - l[11] * ld[7] - l[12] * ld[8] - l[13] * ld[9];
    l[14] = ld[14] * id[4];
    ld[19] = ld[19] - l[15] * ld[6] - l[16] * ld[7] - l[17] * ld[8] - l[18] * ld[9];
    l[19] = ld[19] * id[4];
    ld[25] = ld[25] - l[21] * ld[6] - l[22] * ld[7] - l[23] * ld[8] - l[24] * ld[9];
    l[25] = ld[25] * id[4];
    ld[32] = ld[32] - l[28] * ld[6] - l[29] * ld[7] - l[30] * ld[8] - l[31] * ld[9];
    l[32] = ld[32] * id[4];
    ld[40] = ld[40] - l[36] * ld[6] - l[37] * ld[7] - l[38] * ld[8] - l[39] * ld[9];
    l[40] = ld[40] * id[4];
    ld[59] = ld[59] - l[55] * ld[6] - l[56] * ld[7] - l[57] * ld[8] - l[58] * ld[9];
    l[59] = ld[59] * id[4];
    ld[69] = ld[69] - l[65] * ld[6] - l[66] * ld[7] - l[67] * ld[8] - l[68] * ld[9];
    l[69] = ld[69] * id[4];
    ld[80] = ld[80] - l[76] * ld[6] - l[77] * ld[7] - l[78] * ld[8] - l[79] * ld[9];
    l[80] = ld[80] * id[4];
    ld[95] = ld[95] - l[91] * ld[6] - l[92] * ld[7] - l[93] * ld[8] - l[94] * ld[9];
    l[95] = ld[95] * id[4];
    /* column 5 */
    d = a[5] - l[10] * ld[10] - l[11] * ld[11] - l[12] * ld[12] - l[13] * ld[13] - l[14] * ld[14];
    id[5] = 1 / d;
    ld[20] = ld[20] - l[15] * ld[10] - l[16] * ld[11] - l[17] * ld[12] - l[18] * ld[13] - l[19] * ld[14];
    l[20] = ld[20] * id[5];
    ld[26] = ld[26] - l[21] * ld[10] - l[22] * ld[11] - l[23] * ld[12] - l[24] * ld[13] - l[25] * ld[14];
    l[26] = ld[26] * id[5];
    ld[33] = ld[33] - l[28] * ld[10] - l[29] * ld[11] - l[30] * ld[12] - l[31] * ld[13] - l[32] * ld[14];
    l[33] = ld[33] * id[5];
    ld[41] = ld[41] - l[36] * ld[10] - l[37] * ld[11] - l[38] * ld[12] - l[39] * ld[13] - l[40] * ld[14];
    l[41] = ld[41] * id[5];
    ld[60] = ld[60] - l[55] * ld[10] - l[56] * ld[11] - l[57] * ld[12] - l[58] * ld[13] - l[59] * ld[14];
    l[60] = ld[60] * id[5];
    ld[70] = ld[70] - l[65] * ld[10] - l[66] * ld[11] - l[67] * ld[12] - l[68] * ld[13] - l[69] * ld[14];
    l[70] = ld[70] * id[5];
    ld[81] = ld[81] - l[76] * ld[10] - l[77] * ld[11] - l[78] * ld[12] - l[79] * ld[13] - l[80] * ld[14];
    l[81] = ld[81] * id[5];
    ld[96] = ld[96] - l[91] * ld[10] - l[92] * ld[11] - l[93] * ld[12] - l[94] * ld[13] - l[95] * ld[14];
    l[96] = ld[96] * id[5];
    /* column 6 */
    d = a[6] - l[15] * ld[15] - l[16] * ld[16] - l[17] * ld[17] - l[18] * ld[18] - l[19] * ld[19] - l[20] * ld[20];
    id[6] = 1 / d;
    ld[27] = ld[27] - l[21] * ld[15] - l[22] * ld[16] - l[23] * ld[17] - l[24] * ld[18] - l[25] * ld[19]
        - l[26] * ld[20];
    l[27] = ld[27] * id[6];
    ld[34] = ld[34] - l[28] * ld[15] - l[29] * ld[16] - l[30] * ld[17] - l[31] * ld[18] - l[32] * ld[19]
        - l[33] * ld[20];
    l[34] = ld[34] * id[6];
    ld[42] = ld[42] - l[36] * ld[15] - l[37] * ld[16] - l[38] * ld[17] - l[39] * ld[18] - l[40] * ld[19]
        - l[41] * ld[20];
    l[42] = ld[42] * id[6];
    ld[61] = ld[61] - l[55] * ld[15] - l[56] * ld[16] - l[57] * ld[17] - l[58] * ld[18] - l[59] * ld[19]
        - l[60] * ld[20];
    l[61] = ld[61] * id[6];
    ld[71] = ld[71] - l[65] * ld[15] - l[66] * ld[16] - l[67] * ld[17] - l[68] * ld[18] - l[69] * ld[19]
        - l[70] * ld[20];
    l[71] = ld[71] * id[6];
    ld[82] = ld[82] - l[76] * ld[15] - l[77] * ld[16] - l[78] * ld[17] - l[79] * ld[18] - l[80] * ld[19]
        - l[81] * ld[20];
    l[82] = ld[82] * id[6];
    ld[97] = ld[97] - l[91] * ld[15] - l[92] * ld[16] - l[93] * ld[17] - l[94] * ld[18] - l[95] * ld[19]
        - l[96] * ld[20];
    l[97] = ld[97] * id[6];
    /* column 7 */
    d = a[7] - l[21] * ld[21] - l[22] * ld[22] - l[23] * ld[23] - l[24] * ld[24] - l[25] * ld[25] - l[26] * ld[26]
        - l[27] * ld[27];
    id[7] = 1 / d;
    ld[35] = ld[35] - l[28] * ld[21] - l[29] * ld[22] - l[30] * ld[23] - l[31] * ld[24] - l[32] * ld[25]
        - l[33] * ld[26] - l[34] * ld[27];
    l[35] = ld[35] * id[7];
    ld[43] = ld[43] - l[36] * ld[21] - l[37] * ld[22] - l[38] * ld[23] - l[39] * ld[24] - l[40] * ld[25]
        - l[41] * ld[26] - l[42] * ld[27];
    l[43] = ld[43] * id[7];
    ld[62] = ld[62] - l[55] * ld[21] - l[56] * ld[22] - l[57] * ld[23] - l[58] * ld[24] - l[59] * ld[25]
        - l[60] * ld[26] - l[61] * ld[27];
    l[62] = ld[62] * id[7];
    ld[72] = ld[72] - l[65] * ld[21] - l[66] * ld[22] - l[67] * ld[23] - l[68] * ld[24] - l[69] * ld[25]
        - l[70] * ld[26] - l[71] * ld[27];
    l[72] = ld[72] * id[7];
    ld[83] = ld[83] - l[76] * ld[21] - l[77] * ld[22] - l[78] * ld[23] - l[79] * ld[24] - l[80] * ld[25]
        - l[81] * ld[26] - l[82] * ld[27];
    l[83] = ld[83] * id[7];
    ld[98] = ld[98] - l[91] * ld[21] - l[92] * ld[22] - l[93] * ld[23] - l[94] * ld[24] - l[95] * ld[25]
        - l[96] * ld[26] - l[97] * ld[27];
    l[98] = ld[98] * id[7];
    /* column 8 */
    d = a[8] - l[28] * ld[28] - l[29] * ld[29] - l[30] * ld[30] - l[31] * ld[31] - l[32] * ld[32] - l[33] * ld[33]
        - l[34] * ld[34] - l[35] * ld[35];
    id[8] = 1 / d;
    ld[44] = ld[44] - l[36] * ld[28] - l[37] * ld[29] - l[38] * ld[30] - l[39] * ld[31] - l[40] * ld[32]
        - l[41] * ld[33] - l[42] * ld[34] - l[43] * ld[35];
    l[44] = ld[44] * id[8];
    ld[63] = ld[63] - l[55] * ld[28] - l[56] * ld[29] - l[57] * ld[30] - l[58] * ld[31] - l[59] * ld[32]
        - l[60] * ld[33] - l[61] * ld[34] - l[62] * ld[35];
    l[63] = ld[63] * id[8];
    ld[73] = ld[73] - l[65] * ld[28] - l[66] * ld[29] - l[67] * ld[30] - l[68] * ld[31] - l[69] * ld[32]
        - l[70] * ld[33] - l[71] * ld[34] - l[72] * ld[35];
    l[73] = ld[73] * id[8];
    ld[84] = ld[84] - l[76] * ld[28] - l[77] * ld[29] - l[78] * ld[30] - l[79] * ld[31] - l[80] * ld[32]
        - l[81] * ld[33] - l[82] * ld[34] - l[83] * ld[35];
    l[84] = ld[84] * id[8];
    ld[99] = ld[99] - l[91] * ld[28] - l[92] * ld[29] - l[93] * ld[30] - l[94] * ld[31] - l[95] * ld[32]
        - l[96] * ld[33] - l[97] * ld[34] - l[98] * ld[35];
    l[99] = ld[99] * id[8];
    /* column 9 */
    d = a[9] - l[36] * ld[36] - l[37] * ld[37] - l[38] * ld[38] - l[39] * ld[39] - l[40] * ld[40] - l[41] * ld[41]
        - l[42] * ld[42] - l[43] * ld[43] - l[44] * ld[44];
    id[9] = 1 / d;
    ld[64] = ld[64] - l[55] * ld[36] - l[56] * ld[37] - l[57] * ld[38] - l[58] * ld[39] - l[59] * ld[40]
        - l[60] * ld[41] - l[61] * ld[42] - l[62] * ld[43] - l[63] * ld[44];
    l[64] = ld[64] * id[9];
    ld[74] = ld[74] - l[65] * ld[36] - l[66] * ld[37] - l[67] * ld[38] - l[68] * ld[39] - l[69] * ld[40]
        - l[70] * ld[41] - l[71] * ld[42] - l[72] * ld[43] - l[73] * ld[44];
    l[74] = ld[74] * id[9];
    ld[85] = ld[85] - l[76] * ld[36] - l[77] * ld[37] - l[78] * ld[38] - l[79] * ld[39] - l[80] * ld[40]
        - l[81] * ld[41] - l[82] * ld[42] - l[83] * ld[43] - l[84] * ld[44];
    l[85] = ld[85] * id[9];
    ld[100] = ld[100] - l[91] * ld[36] - l[92] * ld[37] - l[93] * ld[38] - l[94] * ld[39] - l[95] * ld[40]
        - l[96] * ld[41] - l[97] * ld[42] - l[98] * ld[43] - l[99] * ld[44];
    l[100] = ld[100] * id[9];
    /* column 10 */
    d = a[10];
    id[10] = 1 / d;
    l[45] = ld[45] * id[10];
    l[46] = ld[46] * id[10];
    l[48] = ld[48] * id[10];
    l[51] = ld[51] * id[10];
    l[111] = ld[111] * id[10];
    l[120] = ld[120] * id[10];
    l[130] = ld[130] * id[10];
    l[141] = ld[141] * id[10];
    l[153] = ld[153] * id[10];
    /* column 11 */
    d = a[11] - l[45] * ld[45];
    id[11] = 1 / d;
    ld[47] = ld[47] - l[46] * ld[45];
    l[47] = ld[47] * id[11];
    ld[49] = ld[49] - l[48] * ld[45];
    l[49] = ld[49] * id[11];
    ld[52] = ld[52] - l[51] * ld[45];
    l[52] = ld[52] * id[11];
    ld[112] = ld[112] - l[111] * ld[45];
    l[112] = ld[112] * id[11];
    ld[121] = ld[121] - l[120] * ld[45];
    l[121] = ld[121] * id[11];
    ld[131] = ld[131] - l[130] * ld[45];
    l[131] = ld[131] * id[11];
    ld[142] = ld[142] - l[141] * ld[45];
    l[142] = ld[142] * id[11];
    ld[154] = ld[154] - l[153] * ld[45];
    l[154] = ld[154] * id[11];
    /* column 12 */
    d = a[12] - l[46] * ld[46] - l[47] * ld[47];
    id[12] = 1 / d;
    ld[50] = ld[50] - l[48] * ld[46] - l[49] * ld[47];
    l[50] = ld[50] * id[12];
    ld[53] = ld[53] - l[51] * ld[46] - l[52] * ld[47];
    l[53] = ld[53] * id[12];
    ld[113] = ld[113] - l[111] * ld[46] - l[112] * ld[47];
    l[113] = ld[113] * id[12];
    ld[122] = ld[122] - l[120] * ld[46] - l[121] * ld[47];
    l[122] = ld[122] * id[12];
    ld[132] = ld[132] - l[130] * ld[46] - l[131] * ld[47];
    l[132] = ld[132] * id[12];
    ld[143] = ld[143] - l[141] * ld[46] - l[142] * ld[47];
    l[143] = ld[143] * id[12];
    ld[155] = ld[155] - l[153] * ld[46] - l[154] * ld[47];
    l[155] = ld[155] * id[12];
    /* column 13 */
    d = a[13] - l[48] * ld[48] - l[49] * ld[49] - l[50] * ld[50];
    id[13] = 1 / d;
    ld[54] = ld[54] - l[51] * ld[48] - l[52] * ld[49] - l[53] * ld[50];
    l[54] = ld[54] * id[13];
    ld[114] = ld[114] - l[111] * ld[48] - l[112] * ld[49] - l[113] * ld[50];
    l[114] = ld[114] * id[13];
    ld[123] = ld[123] - l[120] * ld[48] - l[121] * ld[49] - l[122] * ld[50];
    l[123] = ld[123] * id[13];
    ld[133] = ld[133] - l[130] * ld[48] - l[131] * ld[49] - l[132] * ld[50];
    l[133] = ld[133] * id[13];
    ld[144] = ld[144] - l[141] * ld[48] - l[142] * ld[49] - l[143] * ld[50];
    l[144] = ld[144] * id[13];
    ld[156] = ld[156] - l[153] * ld[48] - l[154] * ld[49] - l[155] * ld[50];
    l[156] = ld[156] * id[13];
    /* column 14 */
    d = a[14] - l[51] * ld[51] - l[52] * ld[52] - l[53] * ld[53] - l[54] * ld[54];
    id[14] = 1 / d;
    ld[115] = ld[115] - l[111] * ld[51] - l[112] * ld[52] - l[113] * ld[53] - l[114] * ld[54];
    l[115] = ld[115] * id[14];
    ld[124] = ld[124] - l[120] * ld[51] - l[121] * ld[52] - l[122] * ld[53] - l[123] * ld[54];
    l[124] = ld[124] * id[14];
    ld[134] = ld[134] - l[130] * ld[51] - l[131] * ld[52] - l[132] * ld[53] - l[133] * ld[54];
    l[134] = ld[134] * id[14];
    ld[145] = ld[145] - l[141] * ld[51] - l[142] * ld[52] - l[143] * ld[53] - l[144] * ld[54];
    l[145] = ld[145] * id[14];
    ld[157] = ld[157] - l[153] * ld[51] - l[154] * ld[52] - l[155] * ld[53] - l[156] * ld[54];
    l[157] = ld[157] * id[14];
    /* column 15 */
    d = a[15] - l[55] * ld[55] - l[56] * ld[56] - l[57] * ld[57] - l[58] * ld[58] - l[59] * ld[59] - l[60] * ld[60]
        - l[61] * ld[61] - l[62] * ld[62] - l[63] * ld[63] - l[64] * ld[64];
    id[15] = 1 / d;
    ld[75] = ld[75] - l[65] * ld[55] - l[66] * ld[56] - l[67] * ld[57] - l[68] * ld[58] - l[69] * ld[59]
        - l[70] * ld[60] - l[71] * ld[61] - l[72] * ld[62] - l[73] * ld[63] - l[74] * ld[64];
    l[75] = ld[75] * id[15];
    ld[86] = ld[86] - l[76] * ld[55] - l[77] * ld[56] - l[78] * ld[57] - l[79] * ld[58] - l[80] * ld[59]
        - l[81] * ld[60] - l[82] * ld[61] - l[83] * ld[62] - l[84] * ld[63] - l[85] * ld[64];
    l[86] = ld[86] * id[15];
    ld[101] = ld[101] - l[91] * ld[55] - l[92] * ld[56] - l[93] * ld[57] - l[94] * ld[58] - l[95] * ld[59]
        - l[96] * ld[60] - l[97] * ld[61] - l[98] * ld[62] - l[99] * ld[63] - l[100] * ld[64];
    l[101] = ld[101] * id[15];
    l[116] = ld[116] * id[15];
    l[125] = ld[125] * id[15];
    l[135] = ld[135] * id[15];
    l[146] = ld[146] * id[15];
    l[158] = ld[158] * id[15];
    l[166] = ld[166] * id[15];
    l[180] = ld[180] * id[15];
    l[195] = ld[195] * id[15];
    l[211] = ld[211] * id[15];
    l[228] = ld[228] * id[15];
    /* column 16 */
    d = a[16] - l[65] * ld[65] - l[66] * ld[66] - l[67] * ld[67] - l[68] * ld[68] - l[69] * ld[69] - l[70] * ld[70]
        - l[71] * ld[71] - l[72] * ld[72] - l[73] * ld[73] - l[74] * ld[74] - l[75] * ld[75];
    id[16] = 1 / d;
    ld[87] = ld[87] - l[76] * ld[65] - l[77] * ld[66] - l[78] * ld[67] - l[79] * ld[68] - l[80] * ld[69]
        - l[81] * ld[70] - l[82] * ld[71] - l[83] * ld[72] - l[84] * ld[73] - l[85] * ld[74] - l[86] * ld[75];
    l[87] = ld[87] * id[16];
    ld[102] = ld[102] - l[91] * ld[65] - l[92] * ld[66] - l[93] * ld[67] - l[94] * ld[68] - l[95] * ld[69]
        - l[96] * ld[70] - l[97] * ld[71] - l[98] * ld[72] - l[99] * ld[73] - l[100] * ld[74] - l[101] * ld[75];
    l[102] = ld[102] * id[16];
    ld[117] = ld[117] - l[116] * ld[75];
    l[117] = ld[117] * id[16];
    ld[126] = ld[126] - l[125] * ld[75];
    l[126] = ld[126] * id[16];
    ld[136] = ld[136] - l[135] * ld[75];
    l[136] = ld[136] * id[16];
    ld[147] = ld[147] - l[146] * ld[75];
    l[147] = ld[147] * id[16];
    ld[159] = ld[159] - l[158] * ld[75];
    l[159] = ld[159] * id[16];
    ld[167] = ld[167] - l[166] * ld[75];
    l[167] = ld[167] * id[16];
    ld[181] = ld[181] - l[180] * ld[75];
    l[181] = ld[181] * id[16];
    ld[196] = ld[196] - l[195] * ld[75];
    l[196] = ld[196] * id[16];
    ld[212] = ld[212] - l[211] * ld[75];
    l[212] = ld[212] * id[16];
    ld[229] = ld[229] - l[228] * ld[75];
    l[229] = ld[229] * id[16];
    /* column 17 */
    d = a[17] - l[76] * ld[76] - l[77] * ld[77] - l[78] * ld[78] - l[79] * ld[79] - l[80] * ld[80] - l[81] * ld[81]
        - l[82] * ld[82] - l[83] * ld[83] - l[84] * ld[84] - l[85] * ld[85] - l[86] * ld[86] - l[87] * ld[87];
    id[17] = 1 / d;
    ld[103] = ld[103] - l[91] * ld[76] - l[92] * ld[77] - l[93] * ld[78] - l[94] * ld[79] - l[95] * ld[80]
        - l[96] * ld[81] - l[97] * ld[82] - l[98] * ld[83] - l[99] * ld[84] - l[100] * ld[85] - l[101] * ld[86]
        - l[102] * ld[87];
    l[103] = ld[103] * id[17];
    ld[118] = ld[118] - l[116] * ld[86] - l[117] * ld[87];
    l[118] = ld[118] * id[17];
    ld[127] = ld[127] - l[125] * ld[86] - l[126] * ld[87];
    l[127] = ld[127] * id[17];
    ld[137] = ld[137] - l[135] * ld[86] - l[136] * ld[87];
    l[137] = ld[137] * id[17];
    ld[148] = ld[148] - l[146] * ld[86] - l[147] * ld[87];
    l[148] = ld[148] * id[17];
    ld[160] = ld[160] - l[158] * ld[86] - l[159] * ld[87];
    l[160] = ld[160] * id[17];
    ld[168] = ld[168] - l[166] * ld[86] - l[167] * ld[87];
    l[168] = ld[168] * id[17];
    ld[182] = ld[182] - l[180] * ld[86] - l[181] * ld[87];
    l[182] = ld[182] * id[17];
    ld[197] = ld[197] - l[195] * ld[86] - l[196] * ld[87];
    l[197] = ld[197] * id[17];
    ld[213] = ld[213] - l[211] * ld[86] - l[212] * ld[87];
    l[213] = ld[213] * id[17];
    ld[230] = ld[230] - l[228] * ld[86] - l[229] * ld[87];
    l[230] = ld[230] * id[17];
    /* column 18 */
    d = a[18];
    id[18] = 1 / d;
    l[88] = ld[88] * id[18];
    l[89] = ld[89] * id[18];
    l[104] = ld[104] * id[18];
    l[107] = ld[107] * id[18];
    l[169] = ld[169] * id[18];
    l[183] = ld[183] * id[18];
    l[198] = ld[198] * id[18];
    l[214] = ld[214] * id[18];
    l[231] = ld[231] * id[18];
    /* column 19 */
    d = a[19] - l[88] * ld[88];
    id[19] = 1 / d;
    ld[90] = ld[90] - l[89] * ld[88];
    l[90] = ld[90] * id[19];
    ld[105] = ld[105] - l[104] * ld[88];
    l[105] = ld[105] * id[19];
    ld[108] = ld[108] - l[107] * ld[88];
    l[108] = ld[108] * id[19];
    ld[170] = ld[170] - l[169] * ld[88];
    l[170] = ld[170] * id[19];
    ld[184] = ld[184] - l[183] * ld[88];
    l[184] = ld[184] * id[19];
    ld[199] = ld[199] - l[198] * ld[88];
    l[199] = ld[199] * id[19];
    ld[215] = ld[215] - l[214] * ld[88];
    l[215] = ld[215] * id[19];
    ld[232] = ld[232] - l[231] * ld[88];
    l[232] = ld[232] * id[19];
    /* column 20 */
    d = a[20] - l[89] * ld[89] - l[90] * ld[90];
    id[20] = 1 / d;
    ld[106] = ld[106] - l[104] * ld[89] - l[105] * ld[90];
    l[106] = ld[106] * id[20];
    ld[109] = ld[109] - l[107] * ld[89] - l[108] * ld[90];
    l[109] = ld[109] * id[20];
    ld[171] = ld[171] - l[169] * ld[89] - l[170] * ld[90];
    l[171] = ld[171] * id[20];
    ld[185] = ld[185] - l[183] * ld[89] - l[184] * ld[90];
    l[185] = ld[185] * id[20];
    ld[200] = ld[200] - l[198] * ld[89] - l[199] * ld[90];
    l[200] = ld[200] * id[20];
    ld[216] = ld[216] - l[214] * ld[89] - l[215] * ld[90];
    l[216] = ld[216] * id[20];
    ld[233] = ld[233] - l[231] * ld[89] - l[232] * ld[90];
    l[233] = ld[233] * id[20];
    /* column 21 */
    d = a[21] - l[91] * ld[91] - l[92] * ld[92] - l[93] * ld[93] - l[94] * ld[94] - l[95] * ld[95] - l[96] * ld[96]
        - l[97] * ld[97] - l[98] * ld[98] - l[99] * ld[99] - l[100] * ld[100] - l[101] * ld[101] - l[102] * ld[102]
        - l[103] * ld[103];
    id[21] = 1 / d;
    ld[119] = ld[119] - l[116] * ld[101] - l[117] * ld[102] - l[118] * ld[103];
    l[119] = ld[119] * id[21];
    ld[128] = ld[128] - l[125] * ld[101] - l[126] * ld[102] - l[127] * ld[103];
    l[128] = ld[128] * id[21];
    ld[138] = ld[138] - l[135] * ld[101] - l[136] * ld[102] - l[137] * ld[103];
    l[138] = ld[138] * id[21];
    ld[149] = ld[149] - l[146] * ld[101] - l[147] * ld[102] - l[148] * ld[103];
    l[149] = ld[149] * id[21];
    ld[161] = ld[161] - l[158] * ld[101] - l[159] * ld[102] - l[160] * ld[103];
    l[161] = ld[161] * id[21];
    ld[172] = ld[172] - l[166] * ld[101] - l[167] * ld[102] - l[168] * ld[103];
    l[172] = ld[172] * id[21];
    ld[186] = ld[186] - l[180] * ld[101] - l[181] * ld[102] - l[182] * ld[103];
    l[186] = ld[186] * id[21];
    ld[201] = ld[201] - l[195] * ld[101] - l[196] * ld[102] - l[197] * ld[103];
    l[201] = ld[201] * id[21];
    ld[217] = ld[217] - l[211] * ld[101] - l[212] * ld[102] - l[213] * ld[103];
    l[217] = ld[217] * id[21];
    ld[234] = ld[234] - l[228] * ld[101] - l[229] * ld[102] - l[230] * ld[103];
    l[234] = ld[234] * id[21];
    /* column 22 */
    d = a[22] - l[104] * ld[104] - l[105] * ld[105] - l[106] * ld[106];
    id[22] = 1 / d;
    ld[110] = ld[110] - l[107] * ld[104] - l[108] * ld[105] - l[109] * ld[106];
    l[110] = ld[110] * id[22];
    ld[173] = ld[173] - l[169] * ld[104] - l[170] * ld[105] - l[171] * ld[106];
    l[173] = ld[173] * id[22];
    ld[187] = ld[187] - l[183] * ld[104] - l[184] * ld[105] - l[185] * ld[106];
    l[187] = ld[187] * id[22];
    ld[202] = ld[202] - l[198] * ld[104] - l[199] * ld[105] - l[200] * ld[106];
    l[202] = ld[202] * id[22];
    ld[218] = ld[218] - l[214] * ld[104] - l[215] * ld[105] - l[216] * ld[106];
    l[218] = ld[218] * id[22];
    ld[235] = ld[235] - l[231] * ld[104] - l[232] * ld[105] - l[233] * ld[106];
    l[235] = ld[235] * id[22];
    /* column 23 */
    d = a[23] - l[107] * ld[107] - l[108] * ld[108] - l[109] * ld[109] - l[110] * ld[110];
    id[23] = 1 / d;
    ld[174] = ld[174] - l[169] * ld[107] - l[170] * ld[108] - l[171] * ld[109] - l[173] * ld[110];
    l[174] = ld[174] * id[23];
    ld[188] = ld[188] - l[183] * ld[107] - l[184] * ld[108] - l[185] * ld[109] - l[187] * ld[110];
    l[188] = ld[188] * id[23];
    ld[203] = ld[203] - l[198] * ld[107] - l[199] * ld[108] - l[200] * ld[109] - l[202] * ld[110];
    l[203] = ld[203] * id[23];
    ld[219] = ld[219] - l[214] * ld[107] - l[215] * ld[108] - l[216] * ld[109] - l[218] * ld[110];
    l[219] = ld[219] * id[23];
    ld[236] = ld[236] - l[231] * ld[107] - l[232] * ld[108] - l[233] * ld[109] - l[235] * ld[110];
    l[236] = ld[236] * id[23];
    /* column 24 */
    d = a[24] - l[111] * ld[111] - l[112] * ld[112] - l[113] * ld[113] - l[114] * ld[114] - l[115] * ld[115]
        - l[116] * ld[116] - l[117] * ld[117] - l[118] * ld[118] - l[119] * ld[119];
    id[24] = 1 / d;
    ld[129] = ld[129] - l[120] * ld[111] - l[121] * ld[112] - l[122] * ld[113] - l[123] * ld[114] - l[124] * ld[115]
        - l[125] * ld[116] - l[126] * ld[117] - l[127] * ld[118] - l[128] * ld[119];
    l[129] = ld[129] * id[24];
    ld[139] = ld[139] - l[130] * ld[111] - l[131] * ld[112] - l[132] * ld[113] - l[133] * ld[114] - l[134] * ld[115]
        - l[135] * ld[116] - l[136] * ld[117] - l[137] * ld[118] - l[138] * ld[119];
    l[139] = ld[139] * id[24];
    ld[150] = ld[150] - l[141] * ld[111] - l[142] * ld[112] - l[143] * ld[113] - l[144] * ld[114] - l[145] * ld[115]
        - l[146] * ld[116] - l[147] * ld[117] - l[148] * ld[118] - l[149] * ld[119];
    l[150] = ld[150] * id[24];
    ld[162] = ld[162] - l[153] * ld[111] - l[154] * ld[112] - l[155] * ld[113] - l[156] * ld[114] - l[157] * ld[115]
        - l[158] * ld[116] - l[159] * ld[117] - l[160] * ld[118] - l[161] * ld[119];
    l[162] = ld[162] * id[24];
    ld[175] = ld[175] - l[166] * ld[116] - l[167] * ld[117] - l[168] * ld[118] - l[172] * ld[119];
    l[175] = ld[175] * id[24];
    ld[189] = ld[189] - l[180] * ld[116] - l[181] * ld[117] - l[182] * ld[118] - l[186] * ld[119];
    l[189] = ld[189] * id[24];
    ld[204] = ld[204] - l[195] * ld[116] - l[196] * ld[117] - l[197] * ld[118] - l[201] * ld[119];
    l[204] = ld[204] * id[24];
    ld[220] = ld[220] - l[211] * ld[116] - l[212] * ld[117] - l[213] * ld[118] - l[217] * ld[119];
    l[220] = ld[220] * id[24];
    ld[237] = ld[237] - l[228] * ld[116] - l[229] * ld[117] - l[230] * ld[118] - l[234] * ld[119];
    l[237] = ld[237] * id[24];
    /* column 25 */
    d = a[25] - l[120] * ld[120] - l[121] * ld[121] - l[122] * ld[122] - l[123] * ld[123] - l[124] * ld[124]
        - l[125] * ld[125] - l[126] * ld[126] - l[127] * ld[127] - l[128] * ld[128] - l[129] * ld[129];
    id[25] = 1 / d;
    ld[140] = ld[140] - l[130] * ld[120] - l[131] * ld[121] - l[132] * ld[122] - l[133] * ld[123] - l[134] * ld[124]
        - l[135] * ld[125] - l[136] * ld[126] - l[137] * ld[127] - l[138] * ld[128] - l[139] * ld[129];
    l[140] = ld[140] * id[25];
    ld[151] = ld[151] - l[141] * ld[120] - l[142] * ld[121] - l[143] * ld[122] - l[144] * ld[123] - l[145] * ld[124]
        - l[146] * ld[125] - l[147] * ld[126] - l[148] * ld[127] - l[149] * ld[128] - l[150] * ld[129];
    l[151] = ld[151] * id[25];
    ld[163] = ld[163] - l[153] * ld[120] - l[154] * ld[121] - l[155] * ld[122] - l[156] * ld[123] - l[157] * ld[124]
        - l[158] * ld[125] - l[159] * ld[126] - l[160] * ld[127] - l[161] * ld[128] - l[162] * ld[129];
    l[163] = ld[163] * id[25];
    ld[176] = ld[176] - l[166] * ld[125] - l[167] * ld[126] - l[168] * ld[127] - l[172] * ld[128] - l[175] * ld[129];
    l[176] = ld[176] * id[25];
    ld[190] = ld[190] - l[180] * ld[125] - l[181] * ld[126] - l[182] * ld[127] - l[186] * ld[128] - l[189] * ld[129];
    l[190] = ld[190] * id[25];
    ld[205] = ld[205] - l[195] * ld[125] - l[196] * ld[126] - l[197] * ld[127] - l[201] * ld[128] - l[204] * ld[129];
    l[205] = ld[205] * id[25];
    ld[221] = ld[221] - l[211] * ld[125] - l[212] * ld[126] - l[213] * ld[127] - l[217] * ld[128] - l[220] * ld[129];
    l[221] = ld[221] * id[25];
    ld[238] = ld[238] - l[228] * ld[125] - l[229] * ld[126] - l[230] * ld[127] - l[234] * ld[128] - l[237] * ld[129];
    l[238] = ld[238] * id[25];
    /* column 26 */
    d = a[26] - l[130] * ld[130] - l[131] * ld[131] - l[132] * ld[132] - l[133] * ld[133] - l[134] * ld[134]
        - l[135] * ld[135] - l[136] * ld[136] - l[137] * ld[137] - l[138] * ld[138] - l[139] * ld[139]
        - l[140] * ld[140];
    id[26] = 1 / d;
    ld[152] = ld[152] - l[141] * ld[130] - l[142] * ld[131] - l[143] * ld[132] - l[144] * ld[133] - l[145] * ld[134]
        - l[146] * ld[135] - l[147] * ld[136] - l[148] * ld[137] - l[149] * ld[138] - l[150] * ld[139]
        - l[151] * ld[140];
    l[152] = ld[152] * id[26];
    ld[164] = ld[164] - l[153] * ld[130] - l[154] * ld[131] - l[155] * ld[132] - l[156] * ld[133] - l[157] * ld[134]
        - l[158] * ld[135] - l[159] * ld[136] - l[160] * ld[137] - l[161] * ld[138] - l[162] * ld[139]
        - l[163] * ld[140];
    l[164] = ld[164] * id[26];
    ld[177] = ld[177] - l[166] * ld[135] - l[167] * ld[136] - l[168] * ld[137] - l[172] * ld[138] - l[175] * ld[139]
        - l[176] * ld[140];
    l[177] = ld[177] * id[26];
    ld[191] = ld[191] - l[180] * ld[135] - l[181] * ld[136] - l[182] * ld[137] - l[186] * ld[138] - l[189] * ld[139]
        - l[190] * ld[140];
    l[191] = ld[191] * id[26];
    ld[206] = ld[206] - l[195] * ld[135] - l[196] * ld[136] - l[197] * ld[137] - l[201] * ld[138] - l[204] * ld[139]
        - l[205] * ld[140];
    l[206] = ld[206] * id[26];
    ld[222] = ld[222] - l[211] * ld[135] - l[212] * ld[136] - l[213] * ld[137] - l[217] * ld[138] - l[220] * ld[139]
        - l[221] * ld[140];
    l[222] = ld[222] * id[26];
    ld[239] = ld[239] - l[228] * ld[135] - l[229] * ld[136] - l[230] * ld[137] - l[234] * ld[138] - l[237] * ld[139]
        - l[238] * ld[140];
    l[239] = ld[239] * id[26];
    /* column 27 */
    d = a[27] - l[141] * ld[141] - l[142] * ld[142] - l[143] * ld[143] - l[144] * ld[144] - l[145] * ld[145]
        - l[146] * ld[146] - l[147] * ld[147] - l[148] * ld[148] - l[149] * ld[149] - l[150] * ld[150]
        - l[151] * ld[151] - l[152] * ld[152];
    id[27] = 1 / d;
    ld[165] = ld[165] - l[153] * ld[141] - l[154] * ld[142] - l[155] * ld[143] - l[156] * ld[144] - l[157] * ld[145]
        - l[158] * ld[146] - l[159] * ld[147] - l[160] * ld[148] - l[161] * ld[149] - l[162] * ld[150]
        - l[163] * ld[151] - l[164] * ld[152];
    l[165] = ld[165] * id[27];
    ld[178] = ld[178] - l[166] * ld[146] - l[167] * ld[147] - l[168] * ld[148] - l[172] * ld[149] - l[175] * ld[150]
        - l[176] * ld[151] - l[177] * ld[152];
    l[178] = ld[178] * id[27];
    ld[192] = ld[192] - l[180] * ld[146] - l[181] * ld[147] - l[182] * ld[148] - l[186] * ld[149] - l[189] * ld[150]
        - l[190] * ld[151] - l[191] * ld[152];
    l[192] = ld[192] * id[27];
    ld[207] = ld[207] - l[195] * ld[146] - l[196] * ld[147] - l[197] * ld[148] - l[201] * ld[149] - l[204] * ld[150]
        - l[205] * ld[151] - l[206] * ld[152];
    l[207] = ld[207] * id[27];
    ld[223] = ld[223] - l[211] * ld[146] - l[212] * ld[147] - l[213] * ld[148] - l[217] * ld[149] - l[220] * ld[150]
        - l[221] * ld[151] - l[222] * ld[152];
    l[223] = ld[223] * id[27];
    ld[240] = ld[240] - l[228] * ld[146] - l[229] * ld[147] - l[230] * ld[148] - l[234] * ld[149] - l[237] * ld[150]
        - l[238] * ld[151] - l[239] * ld[152];
    l[240] = ld[240] * id[27];
    /* column 28 */
    d = a[28] - l[153] * ld[153] - l[154] * ld[154] - l[155] * ld[155] - l[156] * ld[156] - l[157] * ld[157]
        - l[158] * ld[158] - l[159] * ld[159] - l[160] * ld[160] - l[161] * ld[161] - l[162] * ld[162]
        - l[163] * ld[163] - l[164] * ld[164] - l[165] * ld[165];
    id[28] = 1 / d;
    ld[179] = ld[179] - l[166] * ld[158] - l[167] * ld[159] - l[168] * ld[160] - l[172] * ld[161] - l[175] * ld[162]
        - l[176] * ld[163] - l[177] * ld[164] - l[178] * ld[165];
    l[179] = ld[179] * id[28];
    ld[193] = ld[193] - l[180] * ld[158] - l[181] * ld[159] - l[182] * ld[160] - l[186] * ld[161] - l[189] * ld[162]
        - l[190] * ld[163] - l[191] * ld[164] - l[192] * ld[165];
    l[193] = ld[193] * id[28];
    ld[208] = ld[208] - l[195] * ld[158] - l[196] * ld[159] - l[197] * ld[160] - l[201] * ld[161] - l[204] * ld[162]
        - l[205] * ld[163] - l[206] * ld[164] - l[207] * ld[165];
    l[208] = ld[208] * id[28];
    ld[224] = ld[224] - l[211] * ld[158] - l[212] * ld[159] - l[213] * ld[160] - l[217] * ld[161] - l[220] * ld[162]
        - l[221] * ld[163] - l[222] * ld[164] - l[223] * ld[165];
    l[224] = ld[224] * id[28];
    ld[241] = ld[241] - l[228] * ld[158] - l[229] * ld[159] - l[230] * ld[160] - l[234] * ld[161] - l[237] * ld[162]
        - l[238] * ld[163] - l[239] * ld[164] - l[240] * ld[165];
    l[241] = ld[241] * id[28];
    /* column 29 */
    d = a[29] - l[166] * ld[166] - l[167] * ld[167] - l[168] * ld[168] - l[169] * ld[169] - l[170] * ld[170]
        - l[171] * ld[171] - l[172] * ld[172] - l[173] * ld[173] - l[174] * ld[174] - l[175] * ld[175]
        - l[176] * ld[176] - l[177] * ld[177] - l[178] * ld[178] - l[179] * ld[179];
    id[29] = 1 / d;
    ld[194] = ld[194] - l[180] * ld[166] - l[181] * ld[167] - l[182] * ld[168] - l[183] * ld[169] - l[184] * ld[170]
        - l[185] * ld[171] - l[186] * ld[172] - l[187] * ld[173] - l[188] * ld[174] - l[189] * ld[175]
        - l[190] * ld[176] - l[191] * ld[177] - l[192] * ld[178] - l[193] * ld[179];
    l[194] = ld[194] * id[29];
    ld[209] = ld[209] - l[195] * ld[166] - l[196] * ld[167] - l[197] * ld[168] - l[198] * ld[169] - l[199] * ld[170]
        - l[200] * ld[171] - l[201] * ld[172] - l[202] * ld[173] - l[203] * ld[174] - l[204] * ld[175]
        - l[205] * ld[176] - l[206] * ld[177] - l[207] * ld[178] - l[208] * ld[179];
    l[209] = ld[209] * id[29];
    ld[225] = ld[225] - l[211] * ld[166] - l[212] * ld[167] - l[213] * ld[168] - l[214] * ld[169] - l[215] * ld[170]
        - l[216] * ld[171] - l[217] * ld[172] - l[218] * ld[173] - l[219] * ld[174] - l[220] * ld[175]
        - l[221] * ld[176] - l[222] * ld[177] - l[223] * ld[178] - l[224] * ld[179];
    l[225] = ld[225] * id[29];
    ld[242] = ld[242] - l[228] * ld[166] - l[229] * ld[167] - l[230] * ld[168] - l[231] * ld[169] - l[232] * ld[170]
        - l[233] * ld[171] - l[234] * ld[172] - l[235] * ld[173] - l[236] * ld[174] - l[237] * ld[175]
        - l[238] * ld[176] - l[239] * ld[177] - l[240] * ld[178] - l[241] * ld[179];
    l[242] = ld[242] * id[29];
    /* column 30 */
    d = a[30] - l[180] * ld[180] - l[181] * ld[181] - l[182] * ld[182] - l[183] * ld[183] - l[184] * ld[184]
        - l[185] * ld[185] - l[186] * ld[186] - l[187] * ld[187] - l[188] * ld[188] - l[189] * ld[189]
        - l[190] * ld[190] - l[191] * ld[191] - l[192] * ld[192] - l[193] * ld[193] - l[194] * ld[194];
    id[30] = 1 / d;
    ld[210] = ld[210] - l[195] * ld[180] - l[196] * ld[181] - l[197] * ld[182] - l[198] * ld[183] - l[199] * ld[184]
        - l[200] * ld[185] - l[201] * ld[186] - l[202] * ld[187] - l[203] * ld[188] - l[204] * ld[189]
        - l[205] * ld[190] - l[206] * ld[191] - l[207] * ld[192] - l[208] * ld[193] - l[209] * ld[194];
    l[210] = ld[210] * id[30];
    ld[226] = ld[226] - l[211] * ld[180] - l[212] * ld[181] - l[213] * ld[182] - l[214] * ld[183] - l[215] * ld[184]
        - l[216] * ld[185] - l[217] * ld[186] - l[218] * ld[187] - l[219] * ld[188] - l[220] * ld[189]
        - l[221] * ld[190] - l[222] * ld[191] - l[223] * ld[192] - l[224] * ld[193] - l[225] * ld[194];
    l[226] = ld[226] * id[30];
    ld[243] = ld[243] - l[228] * ld[180] - l[229] * ld[181] - l[230] * ld[182] - l[231] * ld[183] - l[232] * ld[184]
        - l[233] * ld[185] - l[234] * ld[186] - l[235] * ld[187] - l[236] * ld[188] - l[237] * ld[189]
        - l[238] * ld[190] - l[239] * ld[191] - l[240] * ld[192] - l[241] * ld[193] - l[242] * ld[194];
    l[243] = ld[243] * id[30];
    /* column 31 */
    d = a[31] - l[195] * ld[195] - l[196] * ld[196] - l[197] * ld[197] - l[198] * ld[198] - l[199] * ld[199]
        - l[200] * ld[200] - l[201] * ld[201] - l[202] * ld[202] - l[203] * ld[203] - l[204] * ld[204]
        - l[205] * ld[205] - l[206] * ld[206] - l[207] * ld[207] - l[208] * ld[208] - l[209] * ld[209]
        - l[210] * ld[210];
    id[31] = 1 / d;
    ld[227] = ld[227] - l[211] * ld[195] - l[212] * ld[196] - l[213] * ld[197] - l[214] * ld[198] - l[215] * ld[199]
        - l[216] * ld[200] - l[217] * ld[201] - l[218] * ld[202] - l[219] * ld[203] - l[220] * ld[204]
        - l[221] * ld[205] - l[222] * ld[206] - l[223] * ld[207] - l[224] * ld[208] - l[225] * ld[209]
        - l[226] * ld[210];
    l[227] = ld[227] * id[31];
    ld[244] = ld[244] - l[228] * ld[195] - l[229] * ld[196] - l[230] * ld[197] - l[231] * ld[198] - l[232] * ld[199]
        - l[233] * ld[200] - l[234] * ld[201] - l[235] * ld[202] - l[236] * ld[203] - l[237] * ld[204]
        - l[238] * ld[205] - l[239] * ld[206] - l[240] * ld[207] - l[241] * ld[208] - l[242] * ld[209]
        - l[243] * ld[210];
    l[244] = ld[244] * id[31];
    /* column 32 */
    d = a[32] - l[211] * ld[211] - l[212] * ld[212] - l[213] * ld[213] - l[214] * ld[214] - l[215] * ld[215]
        - l[216] * ld[216] - l[217] * ld[217] - l[218] * ld[218] - l[219] * ld[219] - l[220] * ld[220]
        - l[221] * ld[221] - l[222] * ld[222] - l[223] * ld[223] - l[224] * ld[224] - l[225] * ld[225]
        - l[226] * ld[226] - l[227] * ld[227];
    id[32] = 1 / d;
    ld[245] = ld[245] - l[228] * ld[211] - l[229] * ld[212] - l[230] * ld[213] - l[231] * ld[214] - l[232] * ld[215]
        - l[233] * ld[216] - l[234] * ld[217] - l[235] * ld[218] - l[236] * ld[219] - l[237] * ld[220]
        - l[238] * ld[221] - l[239] * ld[222] - l[240] * ld[223] - l[241] * ld[224] - l[242] * ld[225]
        - l[243] * ld[226] - l[244] * ld[227];
    l[245] = ld[245] * id[32];
    /* column 33 */
    d = a[33] - l[228] * ld[228] - l[229] * ld[229] - l[230] * ld[230] - l[231] * ld[231] - l[232] * ld[232]
        - l[233] * ld[233] - l[234] * ld[234] - l[235] * ld[235] - l[236] * ld[236] - l[237] * ld[237]
        - l[238] * ld[238] - l[239] * ld[239] - l[240] * ld[240] - l[241] * ld[241] - l[242] * ld[242]
        - l[243] * ld[243] - l[244] * ld[244] - l[245] * ld[245];
    id[33] = 1 / d;
    /* L y = b */
    y[0] = b[0];
    y[1] = b[1] - l[0] * y[0];
    y[2] = b[2] - l[1] * y[0] - l[2] * y[1];
    y[3] = b[3] - l[3] * y[0] - l[4] * y[1] - l[5] * y[2];
    y[4] = b[4] - l[6] * y[0] - l[7] * y[1] - l[8] * y[2] - l[9] * y[3];
    y[5] = b[5] - l[10] * y[0] - l[11] * y[1] - l[12] * y[2] - l[13] * y[3] - l[14] * y[4];
    y[6] = b[6] - l[15] * y[0] - l[16] * y[1] - l[17] * y[2] - l[18] * y[3] - l[19] * y[4] - l[20] * y[5];
    y[7] = b[7] - l[21] * y[0] - l[22] * y[1] - l[23] * y[2] - l[24] * y[3] - l[25] * y[4] - l[26] * y[5]
        - l[27] * y[6];
    y[8] = b[8] - l[28] * y[0] - l[29] * y[1] - l[30] * y[2] - l[31] * y[3] - l[32] * y[4] - l[33] * y[5]
        - l[34] * y[6] - l[35] * y[7];
    y[9] = b[9] - l[36] * y[0] - l[37] * y[1] - l[38] * y[2] - l[39] * y[3] - l[40] * y[4] - l[41] * y[5]
        - l[42] * y[6] - l[43] * y[7] - l[44] * y[8];
    y[10] = b[10];
    y[11] = b[11] - l[45] * y[10];
    y[12] = b[12] - l[46] * y[10] - l[47] * y[11];
    y[13] = b[13] - l[48] * y[10] - l[49] * y[11] - l[50] * y[12];
    y[14] = b[14] - l[51] * y[10] - l[52] * y[11] - l[53] * y[12] - l[54] * y[13];
    y[15] = b[15] - l[55] * y[0] - l[56] * y[1] - l[57] * y[2] - l[58] * y[3] - l[59] * y[4] - l[60] * y[5]
        - l[61] * y[6] - l[62] * y[7] - l[63] * y[8] - l[64] * y[9];
    y[16] = b[16] - l[65] * y[0] - l[66] * y[1] - l[67] * y[2] - l[68] * y[3] - l[69] * y[4] - l[70] * y[5]
        - l[71] * y[6] - l[72] * y[7] - l[73] * y[8] - l[74] * y[9] - l[75] * y[15];
    y[17] = b[17] - l[76] * y[0] - l[77] * y[1] - l[78] * y[2] - l[79] * y[3] - l[80] * y[4] - l[81] * y[5]
        - l[82] * y[6] - l[83] * y[7] - l[84] * y[8] - l[85] * y[9] - l[86] * y[15] - l[87] * y[16];
    y[18] = b[18];
    y[19] = b[19] - l[88] * y[18];
    y[20] = b[20] - l[89] * y[18] - l[90] * y[19];
    y[21] = b[21] - l[91] * y[0] - l[92] * y[1] - l[93] * y[2] - l[94] * y[3] - l[95] * y[4] - l[96] * y[5]
        - l[97] * y[6] - l[98] * y[7] - l[99] * y[8] - l[100] * y[9] - l[101] * y[15] - l[102] * y[16] - l[103] * y[17];
    y[22] = b[22] - l[104] * y[18] - l[105] * y[19] - l[106] * y[20];
    y[23] = b[23] - l[107] * y[18] - l[108] * y[19] - l[109] * y[20] - l[110] * y[22];
    y[24] = b[24] - l[111] * y[10] - l[112] * y[11] - l[113] * y[12] - l[114] * y[13] - l[115] * y[14] - l[116] * y[15]
        - l[117] * y[16] - l[118] * y[17] - l[119] * y[21];
    y[25] = b[25] - l[120] * y[10] - l[121] * y[11] - l[122] * y[12] - l[123] * y[13] - l[124] * y[14] - l[125] * y[15]
        - l[126] * y[16] - l[127] * y[17] - l[128] * y[21] - l[129] * y[24];
    y[26] = b[26] - l[130] * y[10] - l[131] * y[11] - l[132] * y[12] - l[133] * y[13] - l[134] * y[14] - l[135] * y[15]
        - l[136] * y[16] - l[137] * y[17] - l[138] * y[21] - l[139] * y[24] - l[140] * y[25];
    y[27] = b[27] - l[141] * y[10] - l[142] * y[11] - l[143] * y[12] - l[144] * y[13] - l[145] * y[14] - l[146] * y[15]
        - l[147] * y[16] - l[148] * y[17] - l[149] * y[21] - l[150] * y[24] - l[151] * y[25] - l[152] * y[26];
    y[28] = b[28] - l[153] * y[10] - l[154] * y[11] - l[155] * y[12] - l[156] * y[13] - l[157] * y[14] - l[158] * y[15]
        - l[159] * y[16] - l[160] * y[17] - l[161] * y[21] - l[162] * y[24] - l[163] * y[25] - l[164] * y[26]
        - l[165] * y[27];
    y[29] = b[29] - l[166] * y[15] - l[167] * y[16] - l[168] * y[17] - l[169] * y[18] - l[170] * y[19] - l[171] * y[20]
        - l[172] * y[21] - l[173] * y[22] - l[174] * y[23] - l[175] * y[24] - l[176] * y[25] - l[177] * y[26]
        - l[178] * y[27] - l[179] * y[28];
    y[30] = b[30] - l[180] * y[15] - l[181] * y[16] - l[182] * y[17] - l[183] * y[18] - l[184] * y[19] - l[185] * y[20]
        - l[186] * y[21] - l[187] * y[22] - l[188] * y[23] - l[189] * y[24] - l[190] * y[25] - l[191] * y[26]
        - l[192] * y[27] - l[193] * y[28] - l[194] * y[29];
    y[31] = b[31] - l[195] * y[15] - l[196] * y[16] - l[197] * y[17] - l[198] * y[18] - l[199] * y[19] - l[200] * y[20]
        - l[201] * y[21] - l[202] * y[22] - l[203] * y[23] - l[204] * y[24] - l[205] * y[25] - l[206] * y[26]
        - l[207] * y[27] - l[208] * y[28] - l[209] * y[29] - l[210] * y[30];
    y[32] = b[32] - l[211] * y[15] - l[212] * y[16] - l[213] * y[17] - l[214] * y[18] - l[215] * y[19] - l[216] * y[20]
        - l[217] * y[21] - l[218] * y[22] - l[219] * y[23] - l[220] * y[24] - l[221] * y[25] - l[222] * y[26]
        - l[223] * y[27] - l[224] * y[28] - l[225] * y[29] - l[226] * y[30] - l[227] * y[31];
    y[33] = b[33] - l[228] * y[15] - l[229] * y[16] - l[230] * y[17] - l[231] * y[18] - l[232] * y[19] - l[233] * y[20]
        - l[234] * y[21] - l[235] * y[22] - l[236] * y[23] - l[237] * y[24] - l[238] * y[25] - l[239] * y[26]
        - l[240] * y[27] - l[241] * y[28] - l[242] * y[29] - l[243] * y[30] - l[244] * y[31] - l[245] * y[32];
    /* y / D */
    y[0] *= id[0];
    y[1] *= id[1];
    y[2] *= id[2];
    y[3] *= id[3];
    y[4] *= id[4];
    y[5] *= id[5];
    y[6] *= id[6];
    y[7] *= id[7];
    y[8] *= id[8];
    y[9] *= id[9];
    y[10] *= id[10];
    y[11] *= id[11];
    y[12] *= id[12];
    y[13] *= id[13];
    y[14] *= id[14];
    y[15] *= id[15];
    y[16] *= id[16];
    y[17] *= id[17];
    y[18] *= id[18];
    y[19] *= id[19];
    y[20] *= id[20];
    y[21] *= id[21];
    y[22] *= id[22];
    y[23] *= id[23];
    y[24] *= id[24];
    y[25] *= id[25];
    y[26] *= id[26];
    y[27] *= id[27];
    y[28] *= id[28];
    y[29] *= id[29];
    y[30] *= id[30];
    y[31] *= id[31];
    y[32] *= id[32];
    y[33] *= id[33];
    /* L^T lambda = y / D, from the last row up */
    y[32] = y[32] - l[245] * y[33];
    y[31] = y[31] - l[227] * y[32] - l[244] * y[33];
    y[30] = y[30] - l[210] * y[31] - l[226] * y[32] - l[243] * y[33];
    y[29] = y[29] - l[194] * y[30] - l[209] * y[31] - l[225] * y[32] - l[242] * y[33];
    y[28] = y[28] - l[179] * y[29] - l[193] * y[30] - l[208] * y[31] - l[224] * y[32] - l[241] * y[33];
    y[27] = y[27] - l[165] * y[28] - l[178] * y[29] - l[192] * y[30] - l[207] * y[31] - l[223] * y[32] - l[240] * y[33];
    y[26] = y[26] - l[152] * y[27] - l[164] * y[28] - l[177] * y[29] - l[191] * y[30] - l[206] * y[31] - l[222] * y[32]
        - l[239] * y[33];
    y[25] = y[25] - l[140] * y[26] - l[151] * y[27] - l[163] * y[28] - l[176] * y[29] - l[190] * y[30] - l[205] * y[31]
        - l[221] * y[32] - l[238] * y[33];
    y[24] = y[24] - l[129] * y[25] - l[139] * y[26] - l[150] * y[27] - l[162] * y[28] - l[175] * y[29] - l[189] * y[30]
        - l[204] * y[31] - l[220] * y[32] - l[237] * y[33];
    y[23] = y[23] - l[174] * y[29] - l[188] * y[30] - l[203] * y[31] - l[219] * y[32] - l[236] * y[33];
    y[22] = y[22] - l[110] * y[23] - l[173] * y[29] - l[187] * y[30] - l[202] * y[31] - l[218] * y[32] - l[235] * y[33];
    y[21] = y[21] - l[119] * y[24] - l[128] * y[25] - l[138] * y[26] - l[149] * y[27] - l[161] * y[28] - l[172] * y[29]
        - l[186] * y[30] - l[201] * y[31] - l[217] * y[32] - l[234] * y[33];
    y[20] = y[20] - l[106] * y[22] - l[109] * y[23] - l[171] * y[29] - l[185] * y[30] - l[200] * y[31] - l[216] * y[32]
        - l[233] * y[33];
    y[19] = y[19] - l[90] * y[20] - l[105] * y[22] - l[108] * y[23] - l[170] * y[29] - l[184] * y[30] - l[199] * y[31]
        - l[215] * y[32] - l[232] * y[33];
    y[18] = y[18] - l[88] * y[19] - l[89] * y[20] - l[104] * y[22] - l[107] * y[23] - l[169] * y[29] - l[183] * y[30]
        - l[198] * y[31] - l[214] * y[32] - l[231] * y[33];
    y[17] = y[17] - l[103] * y[21] - l[118] * y[24] - l[127] * y[25] - l[137] * y[26] - l[148] * y[27] - l[160] * y[28]
        - l[168] * y[29] - l[182] * y[30] - l[197] * y[31] - l[213] * y[32] - l[230] * y[33];
    y[16] = y[16] - l[87] * y[17] - l[102] * y[21] - l[117] * y[24] - l[126] * y[25] - l[136] * y[26] - l[147] * y[27]
        - l[159] * y[28] - l[167] * y[29] - l[181] * y[30] - l[196] * y[31] - l[212] * y[32] - l[229] * y[33];
    y[15] = y[15] - l[75] * y[16] - l[86] * y[17] - l[101] * y[21] - l[116] * y[24] - l[125] * y[25] - l[135] * y[26]
        - l[146] * y[27] - l[158] * y[28] - l[166] * y[29] - l[180] * y[30] - l[195] * y[31] - l[211] * y[32]
        - l[228] * y[33];
    y[14] = y[14] - l[115] * y[24] - l[124] * y[25] - l[134] * y[26] - l[145] * y[27] - l[157] * y[28];
    y[13] = y[13] - l[54] * y[14] - l[114] * y[24] - l[123] * y[25] - l[133] * y[26] - l[144] * y[27] - l[156] * y[28];
    y[12] = y[12] - l[50] * y[13] - l[53] * y[14] - l[113] * y[24] - l[122] * y[25] - l[132] * y[26] - l[143] * y[27]
        - l[155] * y[28];
    y[11] = y[11] - l[47] * y[12] - l[49] * y[13] - l[52] * y[14] - l[112] * y[24] - l[121] * y[25] - l[131] * y[26]
        - l[142] * y[27] - l[154] * y[28];
    y[10] = y[10] - l[45] * y[11] - l[46] * y[12] - l[48] * y[13] - l[51] * y[14] - l[111] * y[24] - l[120] * y[25]
        - l[130] * y[26] - l[141] * y[27] - l[153] * y[28];
    y[9] = y[9] - l[64] * y[15] - l[74] * y[16] - l[85] * y[17] - l[100] * y[21];
    y[8] = y[8] - l[44] * y[9] - l[63] * y[15] - l[73] * y[16] - l[84] * y[17] - l[99] * y[21];
    y[7] = y[7] - l[35] * y[8] - l[43] * y[9] - l[62] * y[15] - l[72] * y[16] - l[83] * y[17] - l[98] * y[21];
    y[6] = y[6] - l[27] * y[7] - l[34] * y[8] - l[42] * y[9] - l[61] * y[15] - l[71] * y[16] - l[82] * y[17]
        - l[97] * y[21];
    y[5] = y[5] - l[20] * y[6] - l[26] * y[7] - l[33] * y[8] - l[41] * y[9] - l[60] * y[15] - l[70] * y[16]
        - l[81] * y[17] - l[96] * y[21];
    y[4] = y[4] - l[14] * y[5] - l[19] * y[6] - l[25] * y[7] - l[32] * y[8] - l[40] * y[9] - l[59] * y[15]
        - l[69] * y[16] - l[80] * y[17] - l[95] * y[21];
    y[3] = y[3] - l[9] * y[4] - l[13] * y[5] - l[18] * y[6] - l[24] * y[7] - l[31] * y[8] - l[39] * y[9]
        - l[58] * y[15] - l[68] * y[16] - l[79] * y[17] - l[94] * y[21];
    y[2] = y[2] - l[5] * y[3] - l[8] * y[4] - l[12] * y[5] - l[17] * y[6] - l[23] * y[7] - l[30] * y[8] - l[38] * y[9]
        - l[57] * y[15] - l[67] * y[16] - l[78] * y[17] - l[93] * y[21];
    y[1] = y[1] - l[2] * y[2] - l[4] * y[3] - l[7] * y[4] - l[11] * y[5] - l[16] * y[6] - l[22] * y[7] - l[29] * y[8]
        - l[37] * y[9] - l[56] * y[15] - l[66] * y[16] - l[77] * y[17] - l[92] * y[21];
    y[0] = y[0] - l[0] * y[1] - l[1] * y[2] - l[3] * y[3] - l[6] * y[4] - l[10] * y[5] - l[15] * y[6] - l[21] * y[7]
        - l[28] * y[8] - l[36] * y[9] - l[55] * y[15] - l[65] * y[16] - l[76] * y[17] - l[91] * y[21];
}

/* The patterns, by their numbers: rows, entries of L below the diagonal, assembly pairs without and with a hinge's row,
   the pairs, the code. */
static const struct {
    int rows, entries, linear_pairs, angular_pairs;
    const unsigned short (*pairs)[3];
    void (*assemble)(MbSys *s);
    void (*factor_and_solve)(MbSys *s);
} patterns[] = {
    {40, 330, 378, 112, pattern0_pairs, pattern0_assemble, pattern0_factor_and_solve},
    {34, 246, 256, 124, pattern1_pairs, pattern1_assemble, pattern1_factor_and_solve},
    {34, 246, 256, 124, pattern2_pairs, pattern2_assemble, pattern2_factor_and_solve},
};

/* The pattern of s, if it is one of them (mbody_internal.h). */
void mb_unrolled_find(MbSys *s) {
    int m;
    s->unrolled_assemble = s->unrolled_factor_and_solve = 0;
    s->unrolled_pattern = -1;
    for (m = 0; m < (int)(sizeof(patterns) / sizeof(patterns[0])); m++) {
        if (patterns[m].rows != s->n || patterns[m].entries != s->nnz || patterns[m].linear_pairs != s->npair ||
            patterns[m].angular_pairs != s->napair) {
            continue;
        }
        if (memcmp(patterns[m].pairs, s->pair, sizeof(unsigned short) * 3 * (size_t)(s->npair + s->napair))) continue;
        s->unrolled_assemble = patterns[m].assemble;
        s->unrolled_factor_and_solve = patterns[m].factor_and_solve;
        s->unrolled_pattern = m;
        return;
    }
}
