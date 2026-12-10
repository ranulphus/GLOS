@ECHO OFF
REM gameswatch.txt's: a game's folder copied into C:\GAMES while the Games Library is open
MD C:\GAMES\SPRITE
REM (a slow copy: the library scans the empty folder first, and finds the game when it scans again)
C:\HX\WAITSEC 6
COPY C:\GAMES\TYCOON\TYCOON.EXE C:\GAMES\SPRITE\SPRITE.EXE > NUL
