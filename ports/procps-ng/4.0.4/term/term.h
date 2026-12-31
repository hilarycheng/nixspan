#pragma once
extern int columns,lines,max_colors;
int tputs(const char *,int,int (*)(int));
int tigetnum(const char *);
int tigetflag(const char *);
char *tigetstr(const char *);
#define auto_right_margin 1
#define eat_newline_glitch 1
#define back_tab "\033[Z"
#define cursor_address "\033[%d;%dH"
#define cursor_home "\033[H"
#define cursor_invisible "\033[?25l"
#define cursor_normal "\033[?25h"
#define cursor_visible cursor_normal
#define enter_am_mode "\033[?7h"
#define exit_am_mode "\033[?7l"
#define enter_bold_mode "\033[1m"
#define enter_reverse_mode "\033[7m"
#define exit_attribute_mode "\033[0m"
#define clear_screen "\033[H\033[2J"
#define clr_eol "\033[K"
#define clr_eos "\033[J"
#define keypad_xmit "\033[?1h\033="
#define keypad_local "\033[?1l\033>"
#define key_backspace "\177"
#define key_dc "\033[3~"
#define key_ic "\033[2~"
#define key_home "\033OH"
#define key_end "\033OF"
#define key_npage "\033[6~"
#define key_ppage "\033[5~"
#define key_down "\033OB"
#define key_up "\033OA"
#define key_left "\033OD"
#define key_right "\033OC"
#define orig_pair "\033[39;49m"
#define set_a_foreground "\033[3%dm"
char *tgoto(const char *,int,int);
char *tparm(const char *,int,...);
int setupterm(const char *,int,int *);
