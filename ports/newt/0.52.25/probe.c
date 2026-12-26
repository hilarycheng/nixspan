#include <newt.h>
int main(int argc, char **argv)
{
    (void)argv;
    if (argc > 1) {
        if (newtInit()) return 1;
        newtCls();
        newtWinMessage("Nixspan", "OK", "%s", "Dialog ready");
        newtFinished();
    }
    return 0;
}
