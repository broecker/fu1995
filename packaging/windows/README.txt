flight_unlimited for Windows (64 bit)

Unpack the whole folder: the programs need SDL2.dll next to them.

The game isn't included. Put the image of your Flight Unlimited CD (an .iso or
.bin file, whatever its name) into this folder, and flight_unlimited.exe finds it.
With both editions' images there it takes the Windows 95 one.

Or open a terminal in this folder and name your CD, its image or a folder with
its files:

    flight_unlimited.exe --data D:\
    flight_unlimited.exe --data C:\Games\FlightU.iso

Without the game it flies a placeholder over placeholder hills. --help lists
the options.

fu_res.exe looks into the game's files:

    fu_res.exe models C:\Games\FlightU.iso

Settings are kept in %APPDATA%\fu1995, custom areas (.zip
files, left packed) belong in this folder or in %LOCALAPPDATA%\fu1995\areas.
The menu shows them with "custom content" switched on in the options.

https://github.com/broecker/fu1995
