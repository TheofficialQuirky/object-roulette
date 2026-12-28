# Object Roulette
Have you ever wanted a way to gamble to get rid of all the annoying spikes in a level, with the risk of making the level completely impossible? **Object Roulette** is the mod for you!

## How it works
This mod will add a spinner... wheel... thingy at the bottom of your screen. It will spin every 5 seconds and delete all instances of whatever object it lands on from the level. Due to most levels having a lot of decorative objects, it is slightly biased towards gameplay objects (blocks, spikes, portals etc.) but not enough to prevent winning entirely. This mod works in both Classic and Platformer mode, but it will prevent you from gaining any rewards from the level you're playing. It also has several settings for you to play around with:
* Change **Spin Duration (s)** to decide how often the wheel spins.
* Toggle **Persistent** to make deleted objects stay deleted even after you crash. Objects can only be reset by exiting and re-entering the level.
* Toggle **Enable Chat Votes** to let your live YouTube chat vote on objects to delete. More information below.

## YouTube integration
You must toggle **Persistent** on in order to use this setting. By default, chat votes occur every 10 spins and select 10 random objects for your YouTube chat to decide which ones get deleted. The chat can vote by chatting the number in the top-left corner of the box containing the object they want to delete. The number in the bottom-center of each box shows how many votes the object currently has. The 5 objects with the most votes when the timer ends will be deleted, indicated in advance by a green vote counter. If the vote counter is yellow then it means there is a tie, in which case random objects will be deleted from the tied group until 5 objects in total have been deleted. The default settings are recommended, however you can change them if you want.

In order to hook your stream, paste the **YouTube Stream URL or ID** into the settings menu. The ID is the string after "/watch?v=". This mod won't collect or send any user data or account info anywhere, it will only fetch public live chat messages directly from youtube.com using the provided URL or ID, and it will only do this while a chat vote is occurring. No YouTube account login, OAuth token or API key is required to use this setting. It doesn't even have to be your stream, which is useful for a sort of global multiplayer mode.

## What if it breaks?
If the mod breaks for any reason please DM me on Discord (@theofficialquirky) with the bug and I will work to fix it as soon as possible. You can also DM me if you have any suggestions for the mod itself.
