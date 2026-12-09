The following details need to be stored in `config.txt`:
- API of the fiktive `Do Tasks` app with [[Trello]] Power-Ups
- Token for the xchen@live.no account with Trello
	- Board name
	- List name

To compile the program, the following libraries are needed:
- json-c
- libcurl

In addition, the following programs are needed:
- a C compiler
- make
- pkgconf

The script asks for the title of the card that I want to archive. All cards with the same title will be archived from the list on the board.