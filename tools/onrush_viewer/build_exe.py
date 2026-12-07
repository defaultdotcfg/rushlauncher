"""Build OnRushViewer.exe (single file) with PyInstaller.

    python tools/onrush_viewer/build_exe.py [output folder]

Output: tools/onrush_viewer/dist/OnRushViewer.exe. It holds only the viewer code + static/ UI;
nothing from the game. Put it in the game folder (or anywhere: it asks for the folder once).
Needs: pip install pyinstaller numpy pillow
"""
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))


def main():
    import PyInstaller.__main__
    dist = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, 'dist')   # optional output folder
    work = os.path.join(HERE, 'build')
    PyInstaller.__main__.run([
        os.path.join(HERE, 'server.py'),
        '--name', 'OnRushViewer',
        '--onefile', '--console', '--noconfirm', '--clean',
        '--icon', os.path.join(ROOT, 'src', 'launcher', 'app.ico'),
        '--paths', os.path.join(ROOT, 'scripts'),
        '--paths', HERE,
        '--hidden-import', 'dat_tool', '--hidden-import', 'gso_tool',
        '--add-data', os.path.join(HERE, 'static') + os.pathsep + 'static',
        '--distpath', dist,
        '--workpath', work,
        '--specpath', work,
    ])
    shutil.rmtree(work, ignore_errors=True)
    exe = os.path.join(dist, 'OnRushViewer.exe')
    print('\n%s (%.1f MB)' % (exe, os.path.getsize(exe) / 1e6))


if __name__ == '__main__':
    sys.exit(main())
