#ifndef COMPAT_BSD_TERM_H
#define COMPAT_BSD_TERM_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// It has the terminfo of ncurses' term.h, for the one VT100 the console is.
// That is the calls, cur_term, and every capability name.
// Each capability name is a constant, the VT100's value.
// Every terminal name finds the VT100, so setupterm always succeeds, and the
// capability names hold their values before it is called.
// The calls are in the terminfo package, which curses.h also names, so a BSD
// program reaches them without the curses.
// This header never brings in the names of curses.h, as ncurses' term.h does not,
// since some programs that include it define names that curses.h also has.
// It brings in <termios.h>, as BSD's does, which some programs rely on, and the
// termcap calls of <termcap.h>.
// 16-Dec-2026 claude - comments cleaned for the release.
// 21-Dec-2026 claude - terminfo's calls and capability names.
// 22-Dec-2026 claude - comments cleaned for the release.

#include <termios.h>
#include <termcap.h>

#pragma library(terminfo)

// A terminal, which only the package looks inside.
typedef struct term TERMINAL;

// The terminal setupterm made current, or a null pointer before it.
extern TERMINAL *cur_term;

// Takes the VT100 for any terminal name and makes it cur_term.
// Returns 0, with 1 in *errret when errret is not a null pointer.
int setupterm(const char *term, int fd, int *errret);
// Returns 0, as setupterm does.
int restartterm(const char *term, int fd, int *errret);
// Makes term cur_term.
// Returns the terminal that was cur_term.
TERMINAL *set_curterm(TERMINAL *term);
// Clears cur_term when term is the current terminal.
// Returns 0.
int del_curterm(TERMINAL *term);

// These return a VT100 capability by its short name, such as "cup" for
// cursor_address.
// tigetflag returns 1 or 0, tigetnum a number, or -1 when the VT100 has none, and
// tigetstr a string, or a null pointer when the VT100 has none.
// For a VT100 capability of another kind they return -1, -2 and (char *)-1, as
// ncurses does.
// Any other name reads as a capability that the VT100 lacks.
int tigetflag(const char *capname);
int tigetnum(const char *capname);
char *tigetstr(const char *capname);

// These return str with its parameters put in by terminfo's % language, in a
// static buffer that the next call changes.
// Each parameter is an int.
// They return a null pointer when str takes a parameter as a string, by %s or %l,
// as ncurses does for a string that is not one of the terminal's capabilities.
// tiparm_s passes strings.
char *tparm(const char *str, ...);
char *tiparm(const char *str, ...);
// Returns str with its parameters put in, as tiparm does, from expected parameters.
// Each bit set in mask marks a parameter that is a string, bit 0 for the first.
// Returns a null pointer when str uses more parameters or other strings.
char *tiparm_s(int expected, int mask, const char *str, ...);
// Stores how many parameters str uses in *expected, and which are strings in *mask.
// Returns 0.
int tiscan_s(int *expected, int *mask, const char *str);
// Sends str to the console without its $<..> delays, since nothing needs padding.
// Returns -1 for a null pointer, else 0.
int putp(const char *str);

// The capability names.
// Each is the value that tigetflag, tigetnum or tigetstr returns for the short name
// at the end of its line.
#define auto_left_margin                 0                             // bw
#define auto_right_margin                1                             // am
#define no_esc_ctlc                      0                             // xsb
#define ceol_standout_glitch             0                             // xhp
#define eat_newline_glitch               1                             // xenl
#define erase_overstrike                 0                             // eo
#define generic_type                     0                             // gn
#define hard_copy                        0                             // hc
#define has_meta_key                     0                             // km
#define has_status_line                  0                             // hs
#define insert_null_glitch               0                             // in
#define memory_above                     0                             // da
#define memory_below                     0                             // db
#define move_insert_mode                 0                             // mir
#define move_standout_mode               1                             // msgr
#define over_strike                      0                             // os
#define status_line_esc_ok               0                             // eslok
#define dest_tabs_magic_smso             0                             // xt
#define tilde_glitch                     0                             // hz
#define transparent_underline            0                             // ul
#define xon_xoff                         0                             // xon
#define needs_xon_xoff                   0                             // nxon
#define prtr_silent                      0                             // mc5i
#define hard_cursor                      0                             // chts
#define non_rev_rmcup                    0                             // nrrmc
#define no_pad_char                      0                             // npc
#define non_dest_scroll_region           0                             // ndscr
#define can_change                       0                             // ccc
#define back_color_erase                 0                             // bce
#define hue_lightness_saturation         0                             // hls
#define col_addr_glitch                  0                             // xhpa
#define cr_cancels_micro_mode            0                             // crxm
#define has_print_wheel                  0                             // daisy
#define row_addr_glitch                  0                             // xvpa
#define semi_auto_right_margin           0                             // sam
#define cpi_changes_res                  0                             // cpix
#define lpi_changes_res                  0                             // lpix
#define backspaces_with_bs               0                             // OTbs
#define crt_no_scrolling                 0                             // OTns
#define no_correctly_working_cr          0                             // OTnc
#define gnu_has_meta_key                 0                             // OTMT
#define linefeed_is_newline              0                             // OTNL
#define has_hardware_tabs                0                             // OTpt
#define return_does_clr_eol              0                             // OTxr
#define columns                          80                            // cols
#define init_tabs                        8                             // it
#define lines                            24                            // lines
#define lines_of_memory                  (-1)                          // lm
#define magic_cookie_glitch              (-1)                          // xmc
#define padding_baud_rate                (-1)                          // pb
#define virtual_terminal                 (-1)                          // vt
#define width_status_line                (-1)                          // wsl
#define num_labels                       (-1)                          // nlab
#define label_height                     (-1)                          // lh
#define label_width                      (-1)                          // lw
#define max_attributes                   (-1)                          // ma
#define maximum_windows                  (-1)                          // wnum
#define max_colors                       (-1)                          // colors
#define max_pairs                        (-1)                          // pairs
#define no_color_video                   (-1)                          // ncv
#define buffer_capacity                  (-1)                          // bufsz
#define dot_vert_spacing                 (-1)                          // spinv
#define dot_horz_spacing                 (-1)                          // spinh
#define max_micro_address                (-1)                          // maddr
#define max_micro_jump                   (-1)                          // mjump
#define micro_col_size                   (-1)                          // mcs
#define micro_line_size                  (-1)                          // mls
#define number_of_pins                   (-1)                          // npins
#define output_res_char                  (-1)                          // orc
#define output_res_line                  (-1)                          // orl
#define output_res_horz_inch             (-1)                          // orhi
#define output_res_vert_inch             (-1)                          // orvi
#define print_rate                       (-1)                          // cps
#define wide_char_size                   (-1)                          // widcs
#define buttons                          (-1)                          // btns
#define bit_image_entwining              (-1)                          // bitwin
#define bit_image_type                   (-1)                          // bitype
#define magic_cookie_glitch_ul           (-1)                          // OTug
#define carriage_return_delay            (-1)                          // OTdC
#define new_line_delay                   (-1)                          // OTdN
#define backspace_delay                  (-1)                          // OTdB
#define horizontal_tab_delay             (-1)                          // OTdT
#define number_of_function_keys          (-1)                          // OTkn
#define back_tab                         ((char *)0)                   // cbt
#define bell                             ((char *)0)                   // bel
#define carriage_return                  "\r"                          // cr
#define change_scroll_region             "\033[%i%p1%d;%p2%dr"         // csr
#define clear_all_tabs                   ((char *)0)                   // tbc
#define clear_screen                     "\033[H\033[J"                // clear
#define clr_eol                          "\033[K"                      // el
#define clr_eos                          "\033[J"                      // ed
#define column_address                   ((char *)0)                   // hpa
#define command_character                ((char *)0)                   // cmdch
#define cursor_address                   "\033[%i%p1%d;%p2%dH"         // cup
#define cursor_down                      "\n"                          // cud1
#define cursor_home                      "\033[H"                      // home
#define cursor_invisible                 ((char *)0)                   // civis
#define cursor_left                      "\b"                          // cub1
#define cursor_mem_address               ((char *)0)                   // mrcup
#define cursor_normal                    ((char *)0)                   // cnorm
#define cursor_right                     "\033[C"                      // cuf1
#define cursor_to_ll                     ((char *)0)                   // ll
#define cursor_up                        "\033[A"                      // cuu1
#define cursor_visible                   ((char *)0)                   // cvvis
#define delete_character                 ((char *)0)                   // dch1
#define delete_line                      ((char *)0)                   // dl1
#define dis_status_line                  ((char *)0)                   // dsl
#define down_half_line                   ((char *)0)                   // hd
#define enter_alt_charset_mode           ((char *)0)                   // smacs
#define enter_blink_mode                 ((char *)0)                   // blink
#define enter_bold_mode                  "\033[1m"                     // bold
#define enter_ca_mode                    ((char *)0)                   // smcup
#define enter_delete_mode                ((char *)0)                   // smdc
#define enter_dim_mode                   ((char *)0)                   // dim
#define enter_insert_mode                ((char *)0)                   // smir
#define enter_secure_mode                ((char *)0)                   // invis
#define enter_protected_mode             ((char *)0)                   // prot
#define enter_reverse_mode               "\033[7m"                     // rev
#define enter_standout_mode              "\033[7m"                     // smso
#define enter_underline_mode             "\033[4m"                     // smul
#define erase_chars                      ((char *)0)                   // ech
#define exit_alt_charset_mode            ((char *)0)                   // rmacs
#define exit_attribute_mode              "\033[m"                      // sgr0
#define exit_ca_mode                     ((char *)0)                   // rmcup
#define exit_delete_mode                 ((char *)0)                   // rmdc
#define exit_insert_mode                 ((char *)0)                   // rmir
#define exit_standout_mode               "\033[m"                      // rmso
#define exit_underline_mode              "\033[m"                      // rmul
#define flash_screen                     ((char *)0)                   // flash
#define form_feed                        ((char *)0)                   // ff
#define from_status_line                 ((char *)0)                   // fsl
#define init_1string                     ((char *)0)                   // is1
#define init_2string                     ((char *)0)                   // is2
#define init_3string                     ((char *)0)                   // is3
#define init_file                        ((char *)0)                   // if
#define insert_character                 ((char *)0)                   // ich1
#define insert_line                      ((char *)0)                   // il1
#define insert_padding                   ((char *)0)                   // ip
#define key_backspace                    ((char *)0)                   // kbs
#define key_catab                        ((char *)0)                   // ktbc
#define key_clear                        ((char *)0)                   // kclr
#define key_ctab                         ((char *)0)                   // kctab
#define key_dc                           ((char *)0)                   // kdch1
#define key_dl                           ((char *)0)                   // kdl1
#define key_down                         ((char *)0)                   // kcud1
#define key_eic                          ((char *)0)                   // krmir
#define key_eol                          ((char *)0)                   // kel
#define key_eos                          ((char *)0)                   // ked
#define key_f0                           ((char *)0)                   // kf0
#define key_f1                           ((char *)0)                   // kf1
#define key_f10                          ((char *)0)                   // kf10
#define key_f2                           ((char *)0)                   // kf2
#define key_f3                           ((char *)0)                   // kf3
#define key_f4                           ((char *)0)                   // kf4
#define key_f5                           ((char *)0)                   // kf5
#define key_f6                           ((char *)0)                   // kf6
#define key_f7                           ((char *)0)                   // kf7
#define key_f8                           ((char *)0)                   // kf8
#define key_f9                           ((char *)0)                   // kf9
#define key_home                         ((char *)0)                   // khome
#define key_ic                           ((char *)0)                   // kich1
#define key_il                           ((char *)0)                   // kil1
#define key_left                         ((char *)0)                   // kcub1
#define key_ll                           ((char *)0)                   // kll
#define key_npage                        ((char *)0)                   // knp
#define key_ppage                        ((char *)0)                   // kpp
#define key_right                        ((char *)0)                   // kcuf1
#define key_sf                           ((char *)0)                   // kind
#define key_sr                           ((char *)0)                   // kri
#define key_stab                         ((char *)0)                   // khts
#define key_up                           ((char *)0)                   // kcuu1
#define keypad_local                     "\033[?1l\033>"               // rmkx
#define keypad_xmit                      "\033[?1h\033="               // smkx
#define lab_f0                           ((char *)0)                   // lf0
#define lab_f1                           ((char *)0)                   // lf1
#define lab_f10                          ((char *)0)                   // lf10
#define lab_f2                           ((char *)0)                   // lf2
#define lab_f3                           ((char *)0)                   // lf3
#define lab_f4                           ((char *)0)                   // lf4
#define lab_f5                           ((char *)0)                   // lf5
#define lab_f6                           ((char *)0)                   // lf6
#define lab_f7                           ((char *)0)                   // lf7
#define lab_f8                           ((char *)0)                   // lf8
#define lab_f9                           ((char *)0)                   // lf9
#define meta_off                         ((char *)0)                   // rmm
#define meta_on                          ((char *)0)                   // smm
#define newline                          ((char *)0)                   // nel
#define pad_char                         ((char *)0)                   // pad
#define parm_dch                         ((char *)0)                   // dch
#define parm_delete_line                 ((char *)0)                   // dl
#define parm_down_cursor                 ((char *)0)                   // cud
#define parm_ich                         ((char *)0)                   // ich
#define parm_index                       ((char *)0)                   // indn
#define parm_insert_line                 ((char *)0)                   // il
#define parm_left_cursor                 ((char *)0)                   // cub
#define parm_right_cursor                ((char *)0)                   // cuf
#define parm_rindex                      ((char *)0)                   // rin
#define parm_up_cursor                   ((char *)0)                   // cuu
#define pkey_key                         ((char *)0)                   // pfkey
#define pkey_local                       ((char *)0)                   // pfloc
#define pkey_xmit                        ((char *)0)                   // pfx
#define print_screen                     ((char *)0)                   // mc0
#define prtr_off                         ((char *)0)                   // mc4
#define prtr_on                          ((char *)0)                   // mc5
#define repeat_char                      ((char *)0)                   // rep
#define reset_1string                    ((char *)0)                   // rs1
#define reset_2string                    ((char *)0)                   // rs2
#define reset_3string                    ((char *)0)                   // rs3
#define reset_file                       ((char *)0)                   // rf
#define restore_cursor                   "\0338"                       // rc
#define row_address                      ((char *)0)                   // vpa
#define save_cursor                      "\0337"                       // sc
#define scroll_forward                   "\n"                          // ind
#define scroll_reverse                   "\033M"                       // ri
#define set_attributes                   ((char *)0)                   // sgr
#define set_tab                          ((char *)0)                   // hts
#define set_window                       ((char *)0)                   // wind
#define tab                              "\t"                          // ht
#define to_status_line                   ((char *)0)                   // tsl
#define underline_char                   ((char *)0)                   // uc
#define up_half_line                     ((char *)0)                   // hu
#define init_prog                        ((char *)0)                   // iprog
#define key_a1                           ((char *)0)                   // ka1
#define key_a3                           ((char *)0)                   // ka3
#define key_b2                           ((char *)0)                   // kb2
#define key_c1                           ((char *)0)                   // kc1
#define key_c3                           ((char *)0)                   // kc3
#define prtr_non                         ((char *)0)                   // mc5p
#define char_padding                     ((char *)0)                   // rmp
#define acs_chars                        ((char *)0)                   // acsc
#define plab_norm                        ((char *)0)                   // pln
#define key_btab                         ((char *)0)                   // kcbt
#define enter_xon_mode                   ((char *)0)                   // smxon
#define exit_xon_mode                    ((char *)0)                   // rmxon
#define enter_am_mode                    ((char *)0)                   // smam
#define exit_am_mode                     ((char *)0)                   // rmam
#define xon_character                    ((char *)0)                   // xonc
#define xoff_character                   ((char *)0)                   // xoffc
#define ena_acs                          ((char *)0)                   // enacs
#define label_on                         ((char *)0)                   // smln
#define label_off                        ((char *)0)                   // rmln
#define key_beg                          ((char *)0)                   // kbeg
#define key_cancel                       ((char *)0)                   // kcan
#define key_close                        ((char *)0)                   // kclo
#define key_command                      ((char *)0)                   // kcmd
#define key_copy                         ((char *)0)                   // kcpy
#define key_create                       ((char *)0)                   // kcrt
#define key_end                          ((char *)0)                   // kend
#define key_enter                        ((char *)0)                   // kent
#define key_exit                         ((char *)0)                   // kext
#define key_find                         ((char *)0)                   // kfnd
#define key_help                         ((char *)0)                   // khlp
#define key_mark                         ((char *)0)                   // kmrk
#define key_message                      ((char *)0)                   // kmsg
#define key_move                         ((char *)0)                   // kmov
#define key_next                         ((char *)0)                   // knxt
#define key_open                         ((char *)0)                   // kopn
#define key_options                      ((char *)0)                   // kopt
#define key_previous                     ((char *)0)                   // kprv
#define key_print                        ((char *)0)                   // kprt
#define key_redo                         ((char *)0)                   // krdo
#define key_reference                    ((char *)0)                   // kref
#define key_refresh                      ((char *)0)                   // krfr
#define key_replace                      ((char *)0)                   // krpl
#define key_restart                      ((char *)0)                   // krst
#define key_resume                       ((char *)0)                   // kres
#define key_save                         ((char *)0)                   // ksav
#define key_suspend                      ((char *)0)                   // kspd
#define key_undo                         ((char *)0)                   // kund
#define key_sbeg                         ((char *)0)                   // kBEG
#define key_scancel                      ((char *)0)                   // kCAN
#define key_scommand                     ((char *)0)                   // kCMD
#define key_scopy                        ((char *)0)                   // kCPY
#define key_screate                      ((char *)0)                   // kCRT
#define key_sdc                          ((char *)0)                   // kDC
#define key_sdl                          ((char *)0)                   // kDL
#define key_select                       ((char *)0)                   // kslt
#define key_send                         ((char *)0)                   // kEND
#define key_seol                         ((char *)0)                   // kEOL
#define key_sexit                        ((char *)0)                   // kEXT
#define key_sfind                        ((char *)0)                   // kFND
#define key_shelp                        ((char *)0)                   // kHLP
#define key_shome                        ((char *)0)                   // kHOM
#define key_sic                          ((char *)0)                   // kIC
#define key_sleft                        ((char *)0)                   // kLFT
#define key_smessage                     ((char *)0)                   // kMSG
#define key_smove                        ((char *)0)                   // kMOV
#define key_snext                        ((char *)0)                   // kNXT
#define key_soptions                     ((char *)0)                   // kOPT
#define key_sprevious                    ((char *)0)                   // kPRV
#define key_sprint                       ((char *)0)                   // kPRT
#define key_sredo                        ((char *)0)                   // kRDO
#define key_sreplace                     ((char *)0)                   // kRPL
#define key_sright                       ((char *)0)                   // kRIT
#define key_srsume                       ((char *)0)                   // kRES
#define key_ssave                        ((char *)0)                   // kSAV
#define key_ssuspend                     ((char *)0)                   // kSPD
#define key_sundo                        ((char *)0)                   // kUND
#define req_for_input                    ((char *)0)                   // rfi
#define key_f11                          ((char *)0)                   // kf11
#define key_f12                          ((char *)0)                   // kf12
#define key_f13                          ((char *)0)                   // kf13
#define key_f14                          ((char *)0)                   // kf14
#define key_f15                          ((char *)0)                   // kf15
#define key_f16                          ((char *)0)                   // kf16
#define key_f17                          ((char *)0)                   // kf17
#define key_f18                          ((char *)0)                   // kf18
#define key_f19                          ((char *)0)                   // kf19
#define key_f20                          ((char *)0)                   // kf20
#define key_f21                          ((char *)0)                   // kf21
#define key_f22                          ((char *)0)                   // kf22
#define key_f23                          ((char *)0)                   // kf23
#define key_f24                          ((char *)0)                   // kf24
#define key_f25                          ((char *)0)                   // kf25
#define key_f26                          ((char *)0)                   // kf26
#define key_f27                          ((char *)0)                   // kf27
#define key_f28                          ((char *)0)                   // kf28
#define key_f29                          ((char *)0)                   // kf29
#define key_f30                          ((char *)0)                   // kf30
#define key_f31                          ((char *)0)                   // kf31
#define key_f32                          ((char *)0)                   // kf32
#define key_f33                          ((char *)0)                   // kf33
#define key_f34                          ((char *)0)                   // kf34
#define key_f35                          ((char *)0)                   // kf35
#define key_f36                          ((char *)0)                   // kf36
#define key_f37                          ((char *)0)                   // kf37
#define key_f38                          ((char *)0)                   // kf38
#define key_f39                          ((char *)0)                   // kf39
#define key_f40                          ((char *)0)                   // kf40
#define key_f41                          ((char *)0)                   // kf41
#define key_f42                          ((char *)0)                   // kf42
#define key_f43                          ((char *)0)                   // kf43
#define key_f44                          ((char *)0)                   // kf44
#define key_f45                          ((char *)0)                   // kf45
#define key_f46                          ((char *)0)                   // kf46
#define key_f47                          ((char *)0)                   // kf47
#define key_f48                          ((char *)0)                   // kf48
#define key_f49                          ((char *)0)                   // kf49
#define key_f50                          ((char *)0)                   // kf50
#define key_f51                          ((char *)0)                   // kf51
#define key_f52                          ((char *)0)                   // kf52
#define key_f53                          ((char *)0)                   // kf53
#define key_f54                          ((char *)0)                   // kf54
#define key_f55                          ((char *)0)                   // kf55
#define key_f56                          ((char *)0)                   // kf56
#define key_f57                          ((char *)0)                   // kf57
#define key_f58                          ((char *)0)                   // kf58
#define key_f59                          ((char *)0)                   // kf59
#define key_f60                          ((char *)0)                   // kf60
#define key_f61                          ((char *)0)                   // kf61
#define key_f62                          ((char *)0)                   // kf62
#define key_f63                          ((char *)0)                   // kf63
#define clr_bol                          ((char *)0)                   // el1
#define clear_margins                    ((char *)0)                   // mgc
#define set_left_margin                  ((char *)0)                   // smgl
#define set_right_margin                 ((char *)0)                   // smgr
#define label_format                     ((char *)0)                   // fln
#define set_clock                        ((char *)0)                   // sclk
#define display_clock                    ((char *)0)                   // dclk
#define remove_clock                     ((char *)0)                   // rmclk
#define create_window                    ((char *)0)                   // cwin
#define goto_window                      ((char *)0)                   // wingo
#define hangup                           ((char *)0)                   // hup
#define dial_phone                       ((char *)0)                   // dial
#define quick_dial                       ((char *)0)                   // qdial
#define tone                             ((char *)0)                   // tone
#define pulse                            ((char *)0)                   // pulse
#define flash_hook                       ((char *)0)                   // hook
#define fixed_pause                      ((char *)0)                   // pause
#define wait_tone                        ((char *)0)                   // wait
#define user0                            ((char *)0)                   // u0
#define user1                            ((char *)0)                   // u1
#define user2                            ((char *)0)                   // u2
#define user3                            ((char *)0)                   // u3
#define user4                            ((char *)0)                   // u4
#define user5                            ((char *)0)                   // u5
#define user6                            ((char *)0)                   // u6
#define user7                            ((char *)0)                   // u7
#define user8                            ((char *)0)                   // u8
#define user9                            ((char *)0)                   // u9
#define orig_pair                        ((char *)0)                   // op
#define orig_colors                      ((char *)0)                   // oc
#define initialize_color                 ((char *)0)                   // initc
#define initialize_pair                  ((char *)0)                   // initp
#define set_color_pair                   ((char *)0)                   // scp
#define set_foreground                   ((char *)0)                   // setf
#define set_background                   ((char *)0)                   // setb
#define change_char_pitch                ((char *)0)                   // cpi
#define change_line_pitch                ((char *)0)                   // lpi
#define change_res_horz                  ((char *)0)                   // chr
#define change_res_vert                  ((char *)0)                   // cvr
#define define_char                      ((char *)0)                   // defc
#define enter_doublewide_mode            ((char *)0)                   // swidm
#define enter_draft_quality              ((char *)0)                   // sdrfq
#define enter_italics_mode               ((char *)0)                   // sitm
#define enter_leftward_mode              ((char *)0)                   // slm
#define enter_micro_mode                 ((char *)0)                   // smicm
#define enter_near_letter_quality        ((char *)0)                   // snlq
#define enter_normal_quality             ((char *)0)                   // snrmq
#define enter_shadow_mode                ((char *)0)                   // sshm
#define enter_subscript_mode             ((char *)0)                   // ssubm
#define enter_superscript_mode           ((char *)0)                   // ssupm
#define enter_upward_mode                ((char *)0)                   // sum
#define exit_doublewide_mode             ((char *)0)                   // rwidm
#define exit_italics_mode                ((char *)0)                   // ritm
#define exit_leftward_mode               ((char *)0)                   // rlm
#define exit_micro_mode                  ((char *)0)                   // rmicm
#define exit_shadow_mode                 ((char *)0)                   // rshm
#define exit_subscript_mode              ((char *)0)                   // rsubm
#define exit_superscript_mode            ((char *)0)                   // rsupm
#define exit_upward_mode                 ((char *)0)                   // rum
#define micro_column_address             ((char *)0)                   // mhpa
#define micro_down                       ((char *)0)                   // mcud1
#define micro_left                       ((char *)0)                   // mcub1
#define micro_right                      ((char *)0)                   // mcuf1
#define micro_row_address                ((char *)0)                   // mvpa
#define micro_up                         ((char *)0)                   // mcuu1
#define order_of_pins                    ((char *)0)                   // porder
#define parm_down_micro                  ((char *)0)                   // mcud
#define parm_left_micro                  ((char *)0)                   // mcub
#define parm_right_micro                 ((char *)0)                   // mcuf
#define parm_up_micro                    ((char *)0)                   // mcuu
#define select_char_set                  ((char *)0)                   // scs
#define set_bottom_margin                ((char *)0)                   // smgb
#define set_bottom_margin_parm           ((char *)0)                   // smgbp
#define set_left_margin_parm             ((char *)0)                   // smglp
#define set_right_margin_parm            ((char *)0)                   // smgrp
#define set_top_margin                   ((char *)0)                   // smgt
#define set_top_margin_parm              ((char *)0)                   // smgtp
#define start_bit_image                  ((char *)0)                   // sbim
#define start_char_set_def               ((char *)0)                   // scsd
#define stop_bit_image                   ((char *)0)                   // rbim
#define stop_char_set_def                ((char *)0)                   // rcsd
#define subscript_characters             ((char *)0)                   // subcs
#define superscript_characters           ((char *)0)                   // supcs
#define these_cause_cr                   ((char *)0)                   // docr
#define zero_motion                      ((char *)0)                   // zerom
#define char_set_names                   ((char *)0)                   // csnm
#define key_mouse                        ((char *)0)                   // kmous
#define mouse_info                       ((char *)0)                   // minfo
#define req_mouse_pos                    ((char *)0)                   // reqmp
#define get_mouse                        ((char *)0)                   // getm
#define set_a_foreground                 ((char *)0)                   // setaf
#define set_a_background                 ((char *)0)                   // setab
#define pkey_plab                        ((char *)0)                   // pfxl
#define device_type                      ((char *)0)                   // devt
#define code_set_init                    ((char *)0)                   // csin
#define set0_des_seq                     ((char *)0)                   // s0ds
#define set1_des_seq                     ((char *)0)                   // s1ds
#define set2_des_seq                     ((char *)0)                   // s2ds
#define set3_des_seq                     ((char *)0)                   // s3ds
#define set_lr_margin                    ((char *)0)                   // smglr
#define set_tb_margin                    ((char *)0)                   // smgtb
#define bit_image_repeat                 ((char *)0)                   // birep
#define bit_image_newline                ((char *)0)                   // binel
#define bit_image_carriage_return        ((char *)0)                   // bicr
#define color_names                      ((char *)0)                   // colornm
#define define_bit_image_region          ((char *)0)                   // defbi
#define end_bit_image_region             ((char *)0)                   // endbi
#define set_color_band                   ((char *)0)                   // setcolor
#define set_page_length                  ((char *)0)                   // slines
#define display_pc_char                  ((char *)0)                   // dispc
#define enter_pc_charset_mode            ((char *)0)                   // smpch
#define exit_pc_charset_mode             ((char *)0)                   // rmpch
#define enter_scancode_mode              ((char *)0)                   // smsc
#define exit_scancode_mode               ((char *)0)                   // rmsc
#define pc_term_options                  ((char *)0)                   // pctrm
#define scancode_escape                  ((char *)0)                   // scesc
#define alt_scancode_esc                 ((char *)0)                   // scesa
#define enter_horizontal_hl_mode         ((char *)0)                   // ehhlm
#define enter_left_hl_mode               ((char *)0)                   // elhlm
#define enter_low_hl_mode                ((char *)0)                   // elohlm
#define enter_right_hl_mode              ((char *)0)                   // erhlm
#define enter_top_hl_mode                ((char *)0)                   // ethlm
#define enter_vertical_hl_mode           ((char *)0)                   // evhlm
#define set_a_attributes                 ((char *)0)                   // sgr1
#define set_pglen_inch                   ((char *)0)                   // slength
#define termcap_init2                    ((char *)0)                   // OTi2
#define termcap_reset                    ((char *)0)                   // OTrs
#define linefeed_if_not_lf               ((char *)0)                   // OTnl
#define backspace_if_not_bs              ((char *)0)                   // OTbc
#define other_non_function_keys          ((char *)0)                   // OTko
#define arrow_key_map                    ((char *)0)                   // OTma
#define acs_ulcorner                     ((char *)0)                   // OTG2
#define acs_llcorner                     ((char *)0)                   // OTG3
#define acs_urcorner                     ((char *)0)                   // OTG1
#define acs_lrcorner                     ((char *)0)                   // OTG4
#define acs_ltee                         ((char *)0)                   // OTGR
#define acs_rtee                         ((char *)0)                   // OTGL
#define acs_btee                         ((char *)0)                   // OTGU
#define acs_ttee                         ((char *)0)                   // OTGD
#define acs_hline                        ((char *)0)                   // OTGH
#define acs_vline                        ((char *)0)                   // OTGV
#define acs_plus                         ((char *)0)                   // OTGC
#define memory_lock                      ((char *)0)                   // meml
#define memory_unlock                    ((char *)0)                   // memu
#define box_chars_1                      ((char *)0)                   // box1
// The end of the capability names.

#endif
