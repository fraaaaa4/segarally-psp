// The race's hot loops on the PSP's vector unit, four corners at a time (race_gfx.c has the same in C, tries both once and keeps these
// only if they agree).
.set noreorder
.set noat
.text

.globl rv_points
.ent rv_points
// rv_points(const float *in, float *out, int fours, const float *k): corners of a model (x y z packed) into the camera's space.
// out, for each: x, y, z and a word: the depth in 1/32 m << 5, below it a bit for each side of the view it lies beyond (1 right,
//   2 left, 4 above, 8 below, 16 behind the near plane)
// k: the matrix (three rows of four); the view's half width and half height at depth 1, the near plane, 32; 1 2 4 8; 16 - - -
rv_points:
 lv.q C700,0($7)
 lv.q C710,16($7)
 lv.q C720,32($7)
 lv.q C730,48($7)
 lv.q C600,64($7)
 lv.q C610,80($7)
1:
 lv.s S000,0($4)
 lv.s S001,4($4)
 lv.s S002,8($4)
 lv.s S010,12($4)
 lv.s S011,16($4)
 lv.s S012,20($4)
 lv.s S020,24($4)
 lv.s S021,28($4)
 lv.s S022,32($4)
 lv.s S030,36($4)
 lv.s S031,40($4)
 lv.s S032,44($4)
 vscl.q C100,R000,S700
 vscl.q C200,R001,S701
 vscl.q C110,R000,S710
 vscl.q C210,R001,S711
 vscl.q C120,R000,S720
 vscl.q C220,R001,S721
 vadd.q C100,C100,C200
 vscl.q C200,R002,S702
 vadd.q C110,C110,C210
 vscl.q C210,R002,S712
 vadd.q C120,C120,C220
 vscl.q C220,R002,S722
 vadd.q C100,C100,C200
 vadd.q C110,C110,C210
 vadd.q C120,C120,C220
 vadd.q C100,C100,C700[w,w,w,w]
 vadd.q C110,C110,C710[w,w,w,w]
 vadd.q C120,C120,C720[w,w,w,w]
 addiu $4,$4,48
 addiu $6,$6,-1
 vscl.q C200,C120,S730
 vscl.q C130,C120,S733
 vscl.q C220,C120,S731
 vslt.q C210,C200,C100
 vf2id.q C130,C130,0
 vadd.q C200,C100,C200
 vscl.q C210,C210,S600
 vi2f.q C130,C130,0
 vslt.q C200,C200,C200[0,0,0,0]
 vscl.q C130,C130,S733
 vscl.q C200,C200,S601
 vadd.q C130,C130,C210
 vslt.q C210,C220,C110
 vadd.q C130,C130,C200
 vadd.q C220,C110,C220
 vscl.q C210,C210,S602
 vslt.q C220,C220,C220[0,0,0,0]
 vadd.q C130,C130,C210
 vscl.q C220,C220,S603
 vslt.q C200,C120,C730[z,z,z,z]
 vadd.q C130,C130,C220
 vscl.q C200,C200,S610
 vadd.q C130,C130,C200
 vf2iz.q C130,C130,0
 sv.q R100,0($5)
 sv.q R101,16($5)
 sv.q R102,32($5)
 sv.q R103,48($5)
 bne $6,$0,1b
 addiu $5,$5,64
 jr $31
 nop
.end rv_points

// ---- The lamps' light, in the car's space (x to the side, y up, z ahead) ----------------------------------------------------
// k, sixteen floats a line (glow_set in race_gfx.c):
//    0  C500 .. C530   the beams: how they widen, the lamps' place, the way, the cut above, reach, rise; what spills to the sides
//   16  C600 .. C620   the spill's reach, the most that counts; the tail lamps' red; where each begins (C630 is free)
//   32  C700 .. C730   the strengths of beams and red; the hour's colour, the beams', the red's, a corner's four bytes each
//   48  the camera's space to the car's (three rows with their moves: height above the ground, way before the nose)
//   72  the limits of where a point lies and their bits
.macro GLOW_NUMBERS
 lv.q C500,0($7)
 lv.q C510,16($7)
 lv.q C520,32($7)
 lv.q C530,48($7)
 lv.q C600,64($7)
 lv.q C610,80($7)
 lv.q C620,96($7)
 lv.q C700,128($7)
 lv.q C710,144($7)
 lv.q C720,160($7)
 lv.q C730,176($7)
.endm
.macro GLOW_LIGHT
 // the beams: d in C330, x in C300, height in C310
 vscl.q C120,C330,S501
 vadd.q C130,C300,C500[z,z,z,z]
 vsub.q C430,C300,C500[z,z,z,z]
 vadd.q C120,C120,C500[x,x,x,x]
 vrcp.q C120,C120
 vmul.q C130,C130,C120
 vmul.q C430,C430,C120
 vmul.q C130,C130,C130
 vmul.q C430,C430,C430
 vocp.q C130,C130
 vocp.q C430,C430
 vsat0.q C130,C130
 vsat0.q C430,C430
 vmul.q C130,C130,C130
 vmul.q C430,C430,C430
 vscl.q C120,C330,S523
 vadd.q C130,C130,C430
 vscl.q C430,C330,S521
 vadd.q C120,C120,C520[z,z,z,z]
 vadd.q C430,C430,C520[x,x,x,x]
 vsat0.q C120,C120
 vsat0.q C430,C430
 vmul.q C130,C130,C120
 vscl.q C120,C330,S510
 vmul.q C130,C130,C430
 vscl.q C430,C330,S513
 vadd.q C320,C310,C510[y,y,y,y]
 vmul.q C120,C120,C120
 vadd.q C430,C430,C510[z,z,z,z]
 vmax.q C320,C320,C320[0,0,0,0]
 vscl.q C130,C130,S503
 vrcp.q C430,C430
 vadd.q C120,C120,C120[1,1,1,1]
 vmul.q C320,C320,C430
 vmul.q C320,C320,C320
 vadd.q C320,C320,C320[1,1,1,1]
 vmul.q C120,C120,C320
 vrcp.q C120,C120
 vscl.q C430,C330,S531
 vscl.q C320,C330,S602
 vmul.q C130,C130,C120
 // what spills to the sides
 vadd.q C430,C430,C530[x,x,x,x]
 vocp.q C320,C320
 vrcp.q C430,C430
 vscl.q C120,C330,S601
 vsat0.q C320,C320
 vmul.q C430,C430,C300
 vadd.q C120,C120,C600[x,x,x,x]
 vmul.q C430,C430,C430
 vsat0.q C120,C120
 vocp.q C430,C430
 vmul.q C320,C320,C120
 vsat0.q C430,C430
 vsub.q C120,C310,C530[w,w,w,w]
 vmul.q C430,C430,C430
 vmax.q C120,C120,C120[0,0,0,0]
 vmul.q C430,C430,C320
 vadd.q C120,C120,C120[1,1,1,1]
 vrcp.q C120,C120
 vscl.q C430,C430,S532
 vsge.q C320,C330,C620[y,y,y,y]
 vmul.q C430,C430,C120
 vadd.q C130,C130,C430
 vmul.q C130,C130,C320
 vscl.q C100,C130,S700
 vsub.q C320,C610[x,x,x,x],C330
 // the tail lamps' red: the way behind the car in C320
 vscl.q C120,C320,S612
 vscl.q C430,C320,S613
 vadd.q C120,C120,C610[y,y,y,y]
 vocp.q C430,C430
 vrcp.q C120,C120
 vsat0.q C430,C430
 vmul.q C120,C120,C300
 vmul.q C430,C430,C430
 vmul.q C120,C120,C120
 vmax.q C310,C310,C310[0,0,0,0]
 vocp.q C120,C120
 vsub.q C310,C620[x,x,x,x],C310
 vsat0.q C120,C120
 vmax.q C310,C310,C310[0,0,0,0]
 vmul.q C120,C120,C430
 vsge.q C430,C320,C620[z,z,z,z]
 vmul.q C120,C120,C310
 vmul.q C120,C120,C430
 vscl.q C110,C120,S701
.endm
.macro GLOW_COLOUR
 vadd.q C120,C100,C110
 vmin.q C120,C120,C600[w,w,w,w]
 vscl.q C120,C120,S623
 vocp.q C120,C120
 vmul.q C100,C100,C120
 vmul.q C110,C110,C120
 vscl.q C300,C720,S100
 vscl.q C310,C730,S110
 vscl.q C320,C720,S101
 vscl.q C330,C730,S111
 vadd.q C300,C300,C310
 vadd.q C320,C320,C330
 vadd.q C300,C300,C710
 vadd.q C320,C320,C710
 vscl.q C310,C720,S102
 vscl.q C330,C730,S112
 vscl.q C130,C720,S103
 vscl.q C430,C730,S113
 vadd.q C310,C310,C330
 vadd.q C130,C130,C430
 vadd.q C310,C310,C710
 vadd.q C130,C130,C710
 vf2iz.q C300,C300,23
 vf2iz.q C320,C320,23
 vf2iz.q C310,C310,23
 vf2iz.q C130,C130,23
 vi2uc.q S400,C300
 vi2uc.q S401,C320
 vi2uc.q S402,C310
 vi2uc.q S403,C130
.endm

.globl rv_glow
.ent rv_glow
// rv_glow(const float *in, uint32_t *out, int fours, const float *k): the light at points of the camera's space (x y z -); for each four
// their colours, then for each where it lies about the light, with one bit more if it gets some.
rv_glow:
 GLOW_NUMBERS
 lv.q C200,192($7)
 lv.q C210,208($7)
 lv.q C220,224($7)
1:
 lv.q C000,0($4)
 lv.q C010,16($4)
 lv.q C020,32($4)
 lv.q C030,48($4)
 vscl.q C300,R000,S200
 vscl.q C130,R001,S201
 vscl.q C310,R000,S210
 vscl.q C430,R001,S211
 vscl.q C330,R000,S220
 vscl.q C320,R001,S221
 vadd.q C300,C300,C130
 vscl.q C130,R002,S202
 vadd.q C310,C310,C430
 vscl.q C430,R002,S212
 vadd.q C330,C330,C320
 vscl.q C320,R002,S222
 vadd.q C300,C300,C130
 vadd.q C310,C310,C430
 vadd.q C330,C330,C320
 vadd.q C300,C300,C200[w,w,w,w]
 vadd.q C310,C310,C210[w,w,w,w]
 vadd.q C330,C330,C220[w,w,w,w]
 // where they lie: the limits in C000, C010, the bits in C020, C030
 lv.q C000,288($7)
 lv.q C010,304($7)
 lv.q C020,320($7)
 lv.q C030,336($7)
 vscl.q C130,C330,S531
 vslt.q C400,C330,C000[x,x,x,x]
 vadd.q C130,C130,C530[x,x,x,x]
 vslt.q C410,C000[y,y,y,y],C330
 vscl.q C400,C400,S020
 vslt.q C420,C130,C300
 vscl.q C410,C410,S021
 vadd.q C430,C300,C130
 vscl.q C420,C420,S022
 vadd.q C400,C400,C410
 vslt.q C430,C430,C430[0,0,0,0]
 vadd.q C400,C400,C420
 vscl.q C430,C430,S023
 vsub.q C320,C610[x,x,x,x],C330
 vadd.q C400,C400,C430
 vslt.q C410,C320,C010[x,x,x,x]
 vslt.q C420,C010[y,y,y,y],C320
 vscl.q C410,C410,S030
 vscl.q C420,C420,S031
 vslt.q C430,C000[z,z,z,z],C300
 vadd.q C400,C400,C410
 vslt.q C130,C300,C000[w,w,w,w]
 vscl.q C430,C430,S032
 vadd.q C400,C400,C420
 vscl.q C130,C130,S033
 vslt.q C120,C010[z,z,z,z],C310
 vadd.q C400,C400,C430
 vadd.q C410,C120,C120
 vadd.q C400,C400,C130
 vscl.q C410,C410,S033
 vadd.q C400,C400,C010[w,w,w,w]
 vadd.q C420,C400,C410
 addiu $4,$4,64
 GLOW_LIGHT
 vadd.q C120,C100,C110
 vsge.q C120,C120,C700[w,w,w,w]
 vscl.q C120,C120,S702
 vadd.q C420,C420,C120
 vf2iz.q C420,C420,0
 sv.q C420,16($5)
 GLOW_COLOUR
 addiu $6,$6,-1
 sv.q C400,0($5)
 bne $6,$0,1b
 addiu $5,$5,32
 jr $31
 nop
.end rv_glow
