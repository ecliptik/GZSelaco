Selaco for Apple silicon Macs (unofficial build)
================================================

This is the GZSelaco engine built natively for Apple silicon Macs. It does not
include the game: you need your own copy of Selaco.

1. Drag Selaco.app into Applications.
2. Copy Selaco.ipk3 from your Selaco game folder into one of:
     ~/Documents/Selaco-EA/
     ~/Library/Application Support/Selaco-EA/
   (create the folder if it doesn't exist). To skip copying 3 GB, link it
   instead, in Terminal:
     ln -s /path/to/Selaco.ipk3 ~/Documents/Selaco-EA/Selaco.ipk3
3. Open Selaco. When macOS asks whether Selaco may access your Documents
   folder, choose Allow: the game keeps its saves and settings there.

"Cannot find a game IWAD" means Selaco.ipk3 isn't in either folder.

Requires macOS 27 or later and an Apple silicon Mac.

This is not an official release and is not supported by Altered Orbit Studios.
The engine is free software under the GNU General Public License, version 3;
see the Licenses folder. The source code for this build is at
https://github.com/ecliptik/GZSelaco.
