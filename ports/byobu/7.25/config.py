#!/usr/bin/env python3
"""Return the console to the shell when the Byobu menu exits early."""
import os
import runpy
import sys
import termios


def main():
    if not (os.isatty(0) and os.isatty(1)):
        sys.exit('byobu-config requires an interactive terminal')
    original = termios.tcgetattr(0)
    try:
        runpy.run_path('/usr/libexec/byobu/config.py', run_name='__main__')
    except KeyboardInterrupt:
        return 130
    except FileNotFoundError as error:
        if error.filename not in ('byobu-launcher-install', 'byobu-launcher-uninstall'):
            raise
        return 'Byobu login hooks are unavailable. Start byobu from Fish or Bash.'
    finally:
        # The upstream menu calls finish on success. An interrupted form
        # can leave S-Lang in raw mode with the alternate screen selected.
        if '_snack' in sys.modules and termios.tcgetattr(0) != original:
            try:
                sys.modules['_snack'].finish()
            finally:
                termios.tcsetattr(0, termios.TCSADRAIN, original)


if __name__ == '__main__':
    sys.exit(main())
