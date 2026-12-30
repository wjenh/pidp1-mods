// Written by a60 from wangSolver.a60

#include "algol.h"

// c1 needs -DA_FILES -DA_CHANNELS a_text.c a_file.c a_time.c
#pragma device(ufs)

#pragma stack(4096)

struct a_C1;
typedef void (*a_T1)(struct a_C1 *, int *, const char *, int *);


static int card_37[72];
static int line_37[160];
static int idle_37[4000];
static int first_37[80];
static int source_37[80];
static int low_37[5];
static int high_37[5];
static int cardLength_37;
static int lineLength_37;
static int arrow_37;
static int level_37;
static int used_37;
static int column_37;
static int number_37;
static int start_37;
static int dot_37;
static int comma_37;
static int dash_37;
static int slash_37;
static int blank_37;
static int newLine_37;
static int proofs_37;
static int every_37;
static int valid_37;
static a_file a_given0;
static a_file a_given1;

static void sign_37(a_T1 move_38, struct a_C1 *move_38_env, int channel_38, int *c_38);
static void put_37(int c_40);
static void putText_37(const char *text_42);
static void putNumber_37(int n_44);
static void tabulate_37(int to_46);
static void endLine_37(void);
static void readCard_37(void);
static int isConnective_37(int c_54);
static int isSuffix_37(int c_56, int d_56);
static int endOf_37(int p_58);
static int pastDots_37(int p_63);
static int isList_37(int p_66, int last_66);
static void store_37(int c_69);
static void premise_37(int before_71, int after_71);
static void side_73(int parts_74);
static void reduce_37(int p_79);
static void takeLine_37(void);
static void showLine_37(void);
static int connective_37(void);
static int compare_37(void);
static void prove_37(void);
static void outchar_adapter1_0(struct a_C1 *a_envP, int *p1_110, const char *p2_110, int *p3_110);
static void inchar_adapter2_0(struct a_C1 *a_envP, int *p1_111, const char *p2_111, int *p3_111);

#line 46 "wangSolver.a60"
static void 
sign_37(a_T1 move_38, struct a_C1 *move_38_env, int channel_38, int *c_38)
{
#line 50
    move_38(move_38_env, &channel_38, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,-/ \012abcdefghijklmnopqrstuvwxyz*()+=:;\?!<>[]&%$#@_^|~{}'`\"", c_38);
}

#line 52
static void 
put_37(int c_40)
{
#line 56
    sign_37(outchar_adapter1_0, 0, 1, &c_40);
    column_37 = (c_40 == newLine_37)?0:(column_37 + 1);
}

#line 60
static void 
putText_37(const char *text_42)
{
#line 63
    a_outstring(1, text_42, 63);
    column_37 = column_37 + a_length(text_42);
}

#line 67
static void 
putNumber_37(int n_44)
{
#line 71
    if( n_44 > 9 )
    {
#line 71
        putNumber_37(n_44 / 10);
    }
#line 72
    put_37(27 + n_44 - ((n_44 / 10) * 10));
}

#line 76
static void 
tabulate_37(int to_46)
{
#line 80
    put_37(blank_37);
    while( column_37 = column_37, column_37 < to_46 )
    {
#line 81
        put_37(blank_37);
    }
}

#line 85
static void 
endLine_37(void)
{
#line 87
    tabulate_37((number_37 > 999)?56:((number_37 > 99)?57:((number_37 > 9)?58:59)));
    putNumber_37(number_37);
    put_37(newLine_37);
}

#line 93
static void 
readCard_37(void)
{
int c_53;

#line 96
    cardLength_37 = 0;
next_53: ;
    sign_37(inchar_adapter2_0, 0, 0, &c_53);
    if( c_53 != newLine_37 )
    {
        cardLength_37 = cardLength_37 + 1;
        if( cardLength_37 <= 72 )
        {
#line 102
            (card_37 - 1)[cardLength_37] = (c_53 == 0)?blank_37:c_53;
        }
#line 103
        goto next_53;
    }
}

#line 107
static int 
isConnective_37(int c_54)
{
int isConnective_37_value;

#line 110
    isConnective_37_value = (c_54 == 2) || (c_54 == 3) || (c_54 == 4) || (c_54 == 6) || (c_54 == 9);
#line 107
    return( isConnective_37_value );
}

#line 113
static int 
isSuffix_37(int c_56, int d_56)
{
int isSuffix_37_value;

#line 116
    isSuffix_37_value = ((d_56 >= 27) && (d_56 <= 36)) || (((c_56 == 7) || (c_56 == 8) || (c_56 == 11)) && (d_56 >= 23) && (d_56 <= 26));
#line 113
    return( isSuffix_37_value );
}

#line 120
static int 
endOf_37(int p_58)
{
int q_60;
int need_60;
int c_60;
int endOf_37_value;

#line 125
    q_60 = p_58 - 1;
    need_60 = 1;
    while( need_60 = need_60, need_60 > 0 )
    {
        q_60 = q_60 + 1;
        c_60 = (line_37 - 1)[q_60];
        if( isConnective_37(c_60) )
        {
            if( c_60 != 6 )
            {
#line 133
                need_60 = need_60 + 1;
            }
        }
#line 135
        else if( c_60 <= 26 )
        {
            need_60 = need_60 - 1;
            while( q_60 = q_60, isSuffix_37(c_60, (line_37 - 1)[(q_60 + 1)]) )
            {
#line 138
                q_60 = q_60 + 1;
            }
        }
#line 140
        else if( (c_60 != dot_37) || (q_60 == p_58) )
        {
#line 140
            need_60 = q_60 = 0;
        }
    }
#line 142
    endOf_37_value = q_60;
#line 120
    return( endOf_37_value );
}

#line 146
static int 
pastDots_37(int p_63)
{
int pastDots_37_value;

#line 150
    while( p_63 = p_63, (line_37 - 1)[p_63] == dot_37 )
    {
#line 150
        p_63 = p_63 + 1;
    }
#line 151
    pastDots_37_value = p_63;
#line 146
    return( pastDots_37_value );
}

#line 156
static int 
isList_37(int p_66, int last_66)
{
int e_68;
int isList_37_value;

#line 161
    isList_37_value = 1;
    if( p_66 <= last_66 )
    {
again_68: ;
        e_68 = endOf_37(p_66);
        if( e_68 == 0 )
        {
#line 166
            isList_37_value = 0;
        }
#line 167
        else if( e_68 != last_66 )
        {
            p_66 = e_68 + 2;
            if( (line_37 - 1)[(e_68 + 1)] == comma_37 )
            {
#line 170
                goto again_68;
            }
#line 171
            isList_37_value = 0;
        }
    }
#line 156
    return( isList_37_value );
}

#line 179
static void 
store_37(int c_69)
{
#line 183
    used_37 = used_37 + 1;
    (idle_37 - 1)[used_37] = c_69;
}

#line 190
static void 
premise_37(int before_71, int after_71)
{
#line 217
    level_37 = level_37 + 1;
    (first_37 - 1)[level_37] = used_37 + 1;
    (source_37 - 1)[level_37] = number_37;
    side_73(before_71);
    store_37(dash_37);
    side_73(after_71);
}

#line 194
static void 
side_73(int parts_74)
{
int digit_76 = 0;
int part_76;
int i_76;
int begun_76;
int a_e1;

#line 200
    begun_76 = 0;
    for( a_e1 = 1; ; )
    {
        switch( a_e1 )
        {
            case 1:
#line 201
                digit_76 = 1000;
                a_e1 = 2;
                break;
            case 2:
#line 201
                digit_76 = 100;
                a_e1 = 3;
                break;
            case 3:
#line 201
                digit_76 = 10;
                a_e1 = 4;
                break;
            case 4:
#line 201
                digit_76 = 1;
                a_e1 = 5;
                break;
            default:
                goto a_done1;
        }
#line 203
        part_76 = parts_74 / digit_76;
        parts_74 = parts_74 - (part_76 * digit_76);
        if( part_76 > 0 )
        {
            if( (low_37 - 1)[part_76] <= (high_37 - 1)[part_76] )
            {
                if( begun_76 )
                {
#line 209
                    store_37(comma_37);
                }
#line 210
                for( i_76 = (low_37 - 1)[part_76]; i_76 <= (high_37 - 1)[part_76]; i_76 = i_76 + 1 )
                {
#line 210
                    store_37((line_37 - 1)[i_76]);
                }
#line 211
                begun_76 = 1;
            }
        }
    }
a_done1:
    ;
}

#line 231
static void 
reduce_37(int p_79)
{
int c_81;
int e_81;
int left_81;
int *a_p1;

#line 237
    c_81 = (line_37 - 1)[p_79];
    left_81 = p_79 < arrow_37;
    (low_37 - 1)[2] = pastDots_37(p_79 + 1);
    a_p1 = &(high_37 - 1)[2];
#line 240
    e_81 = *a_p1 = endOf_37((low_37 - 1)[2]);
    if( c_81 != 6 )
    {
        (low_37 - 1)[3] = pastDots_37(e_81 + 1);
        a_p1 = &(high_37 - 1)[3];
#line 244
        e_81 = *a_p1 = endOf_37((low_37 - 1)[3]);
    }
    (low_37 - 1)[1] = left_81?1:(arrow_37 + 1);
    (high_37 - 1)[1] = p_79 - 2;
    (low_37 - 1)[4] = e_81 + 2;
    (high_37 - 1)[4] = left_81?(arrow_37 - 1):lineLength_37;
    (low_37 - 1)[5] = left_81?(arrow_37 + 1):1;
    (high_37 - 1)[5] = left_81?lineLength_37:(arrow_37 - 1);
#line 253
    if( c_81 == 6 )
    {
#line 256
        if( left_81 )
        {
#line 256
            premise_37(14, 52);
        }
        else
        {
#line 256
            premise_37(25, 14);
        }
    }
#line 258
    else if( c_81 == 3 )
    {
#line 261
        if( left_81 )
        {
#line 261
            premise_37(1234, 5);
        }
        else
        {
#line 263
            premise_37(5, 134);
            premise_37(5, 124);
        }
    }
    else if( c_81 == 4 )
    {
#line 270
        if( left_81 )
        {
            premise_37(134, 5);
            premise_37(124, 5);
        }
        else
        {
#line 275
            premise_37(5, 1234);
        }
    }
#line 277
    else if( c_81 == 9 )
    {
#line 280
        if( left_81 )
        {
            premise_37(14, 52);
            premise_37(134, 5);
        }
        else
        {
#line 285
            premise_37(25, 134);
        }
    }
    else
    {
        if( left_81 )
        {
            premise_37(14, 523);
            premise_37(2314, 5);
        }
        else
        {
            premise_37(35, 124);
            premise_37(25, 134);
        }
    }
}

#line 305
static void 
takeLine_37(void)
{
int i_84;

#line 308
    lineLength_37 = used_37 - (first_37 - 1)[level_37] + 1;
    used_37 = (first_37 - 1)[level_37] - 1;
    for( i_84 = 1; i_84 <= lineLength_37; i_84 = i_84 + 1 )
    {
        (line_37 - 1)[i_84] = (idle_37 - 1)[(used_37 + i_84)];
        if( (line_37 - 1)[i_84] == dash_37 )
        {
#line 313
            arrow_37 = i_84;
        }
    }
#line 315
    (line_37 - 1)[(lineLength_37 + 1)] = comma_37;
    level_37 = level_37 - 1;
}

#line 319
static void 
showLine_37(void)
{
int i_88;

#line 322
    if( number_37 > 1 )
    {
        putNumber_37((source_37 - 1)[(level_37 + 1)]);
        put_37(slash_37);
    }
    else
    {
#line 327
        for( i_88 = 1; i_88 <= (start_37 - 1); i_88 = i_88 + 1 )
        {
#line 327
            put_37((card_37 - 1)[i_88]);
        }
    }
#line 328
    for( i_88 = 1; i_88 <= lineLength_37; i_88 = i_88 + 1 )
    {
        put_37((line_37 - 1)[i_88]);
        if( (line_37 - 1)[i_88] == comma_37 )
        {
#line 331
            put_37(blank_37);
        }
    }
#line 333
    endLine_37();
}

#line 337
static int 
connective_37(void)
{
int i_93;
int connective_37_value;

#line 340
    connective_37_value = 0;
    for( i_93 = 1; i_93 <= lineLength_37; i_93 = i_93 + 1 )
    {
#line 342
        if( isConnective_37((line_37 - 1)[i_93]) )
        {
            connective_37_value = i_93;
            goto found_93;
        }
    }
found_93: ;
#line 337
    return( connective_37_value );
}

#line 352
static int 
compare_37(void)
{
int i_97;
int j_97;
int k_97;
int iEnd_97;
int jEnd_97;
int compare_37_value;

#line 355
    compare_37_value = 0;
    i_97 = 1;
    while( i_97 = i_97, i_97 < arrow_37 )
    {
        iEnd_97 = endOf_37(i_97);
        j_97 = arrow_37 + 1;
        while( j_97 = j_97, j_97 <= lineLength_37 )
        {
            jEnd_97 = endOf_37(j_97);
            if( (jEnd_97 - j_97) == (iEnd_97 - i_97) )
            {
                for( k_97 = 0; k_97 <= (iEnd_97 - i_97); k_97 = k_97 + 1 )
                {
#line 367
                    if( (line_37 - 1)[(i_97 + k_97)] != (line_37 - 1)[(j_97 + k_97)] )
                    {
#line 367
                        goto differ_99;
                    }
                }
#line 368
                compare_37_value = 1;
                goto found_97;
            }
differ_99: ;
            j_97 = jEnd_97 + 2;
        }
        i_97 = iEnd_97 + 2;
    }
found_97: ;
#line 352
    return( compare_37_value );
}

#line 380
static void 
prove_37(void)
{
int p_103;
int same_103;

#line 384
    valid_37 = 1;
    number_37 = 0;
    while( number_37 = number_37 + 1, level_37 > 0 )
    {
        takeLine_37();
        if( proofs_37 || (number_37 == 1) )
        {
#line 389
            showLine_37();
        }
#line 390
        p_103 = connective_37();
        if( p_103 > 0 )
        {
#line 391
            reduce_37(p_103);
        }
        else
        {
#line 393
            same_103 = compare_37();
            if( proofs_37 )
            {
                if( same_103 )
                {
#line 396
                    putText_37("    VALID");
                }
                else
                {
#line 396
                    putText_37("    NOT VALID");
                }
#line 397
                endLine_37();
            }
            if( !same_103 )
            {
                valid_37 = 0;
                if( !every_37 )
                {
#line 402
                    level_37 = 0;
                }
            }
        }
    }
#line 406
    tabulate_37(valid_37?51:45);
    if( valid_37 )
    {
#line 407
        putText_37("QED");
    }
    else
    {
#line 407
        putText_37("NOT VALID");
    }
#line 408
    put_37(newLine_37);
    put_37(newLine_37);
}

#line 56
static void 
outchar_adapter1_0(struct a_C1 *a_envP, int *p1_110, const char *p2_110, int *p3_110)
{
#line 56
    a_outchar((*p1_110), p2_110, (*p3_110), 56);
}

#line 98
static void 
inchar_adapter2_0(struct a_C1 *a_envP, int *p1_111, const char *p2_111, int *p3_111)
{
#line 98
    (*p3_111) = a_inchar((*p1_111), p2_111, 98);
}

int
main(void)
{
int i_37;
int p_37;
int *a_p1;

    a_enterFile(&a_given0, "ufs:~wje/wangin.txt", 0, A_IN | A_OUT, 0, 0);
    a_setChannel(0, &a_given0, 0);
    a_enterFile(&a_given1, "~wje/wang.out", 0, A_IN | A_OUT, 0, 0);
    a_setChannel(1, &a_given1, 0);
    a_wait();
    a_startTiming();
#line 414
    proofs_37 = 0;
    every_37 = 1;
#line 417
    dot_37 = 37;
    comma_37 = 38;
    dash_37 = 39;
    slash_37 = 40;
    blank_37 = 41;
    newLine_37 = 42;
    column_37 = 0;
    putText_37("Type a sequent, as 2*45/FDPQ-FP, or a blank line to stop.");
    put_37(newLine_37);
nextCard_37: ;
#line 428
    readCard_37();
    if( cardLength_37 > 72 )
    {
        putText_37("THE CARD IS TOO LONG");
        put_37(newLine_37);
        goto nextCard_37;
    }
#line 436
    for( i_37 = 1; i_37 <= cardLength_37; i_37 = i_37 + 1 )
    {
#line 437
        if( (card_37 - 1)[i_37] != blank_37 )
        {
#line 437
            goto punched_37;
        }
    }
#line 438
    goto finish_37;
punched_37: ;
#line 441
    start_37 = 1;
    for( i_37 = 1; i_37 <= cardLength_37; i_37 = i_37 + 1 )
    {
#line 443
        if( (card_37 - 1)[i_37] == slash_37 )
        {
            start_37 = i_37 + 1;
            goto labelled_37;
        }
    }
labelled_37: ;
#line 451
    a_p1 = &(first_37 - 1)[1];
#line 451
    level_37 = *a_p1 = 1;
    a_p1 = &(source_37 - 1)[1];
#line 452
    *a_p1 = used_37 = arrow_37 = 0;
    for( i_37 = start_37; i_37 <= cardLength_37; i_37 = i_37 + 1 )
    {
        p_37 = (card_37 - 1)[i_37];
        if( (p_37 >= 43) && (p_37 <= 68) )
        {
#line 456
            p_37 = p_37 - 42;
        }
#line 457
        if( p_37 == dash_37 )
        {
#line 457
            arrow_37 = i_37;
        }
#line 458
        if( p_37 != blank_37 )
        {
#line 458
            store_37(p_37);
        }
    }
    if( arrow_37 == 0 )
    {
        for( i_37 = 1; i_37 <= cardLength_37; i_37 = i_37 + 1 )
        {
#line 463
            put_37((card_37 - 1)[i_37]);
        }
#line 464
        number_37 = 1;
        endLine_37();
        goto nextCard_37;
    }
#line 469
    takeLine_37();
    if( isList_37(1, arrow_37 - 1) && isList_37(arrow_37 + 1, lineLength_37) )
    {
#line 473
        level_37 = 1;
        used_37 = lineLength_37;
        prove_37();
    }
    else
    {
        putText_37("NOT A SEQUENT");
        put_37(newLine_37);
    }
    goto nextCard_37;
finish_37: ;
#line 485
    a_leave(0, 485);
    return( 0 );
}

