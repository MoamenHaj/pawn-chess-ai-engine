Made By Moamen Haj Yousef
I.D:212489942
Course: Intro to AI
this readme is just an information how to run the project . all of the documentation are inside the pdf file and the logs i sent with the project .   
To Make tournament using the server.2p.exe and anyaichess.exe file vs bot.exe ( my bot)  work: 
1-first run server using this command: 
.\server2p.exe 9999 logs -v --accept-tournament-cmd --elo --elo-baseline 1500 --elo-k 40

2- choose one of the ai bots to run first using one of these commands : 
.\yourai.exe --net 127.0.0.1 9999 --side w --tour 100 --random-openings --random-plies 1 --seed 1338
.\bot.exe --net 127.0.0.1 9999 --side w --tour 100 --random-openings --random-plies 1 --seed 1338 

3-choose the second as you want also. but make sure its one of these commands:
.\ChessNet.exe --net 127.0.0.1 9999 --side b
.\bot.exe --net 127.0.0.1 9999 --side b

To run it ai vs ai (myai vs myai): setup .
1-first run server using this command:
.\server2p.exe 9999 logs -v --accept-tournament-cmd --elo --elo-baseline 1500 --elo-k 40

2- choose one of the ai bots to run first using one of these commands :
.\bot.exe --net 127.0.0.1 9999 --side w --tour 100 --random-openings --random-plies 1 --seed 1338

3-choose the second as you want also. but make sure its one of these commands:
.\bot.exe --net 127.0.0.1 9999 --side b

to run as human simply just turn off the server (dont use it at all or make sure its not running):
then run this command: 
.\bot.exe --net 127.0.0.1 9999 --side b
 
make sure where you run these files (if you use windows terminal) to enter the file of the ai bots to run from there . as example my bot was on this file path: 
C:\Users\moamen\Desktop\lastaiproject\bot

so we run before using the commands above this command in terminal : 
cd C:\Users\moamen\Desktop\lastaiproject\bot then we use the command of the bot.


if you want to build the .exe again from source file i used this command :
g++ -std=c++17 bot/main.cpp bot/Engine.cpp  -lws2_32 -o bot.exe
make sure to modify the command according to you file path.


if you want to change the setup just change it from the server and all should be ok. 