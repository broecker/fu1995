flight_unlimited for Windows (64 bit)

Unpack the whole folder: the programs need SDL2.dll next to them.

The game isn't included. Open a terminal in this folder and name your
Flight Unlimited CD, its image or a folder with its files:

    flight_unlimited.exe --data D:\
    flight_unlimited.exe --data C:\Games\FlightU.iso

Without --data (a double click) it flies a placeholder over placeholder
hills. --help lists the options.

fu_res.exe looks into the game's files:

    fu_res.exe models C:\Games\FlightU.iso

Settings are kept in %APPDATA%\fu1995, custom areas belong in
%LOCALAPPDATA%\fu1995\areas.

https://github.com/broecker/fu1995
