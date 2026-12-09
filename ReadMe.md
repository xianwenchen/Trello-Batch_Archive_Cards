The script asks for the title of the card that I want to archive. All cards with the same title will be archived from the list on the board.

The following details need to be stored in `config.txt`:
- API of the fiktive `Do Tasks` app with [[Trello]] Power-Ups
- Token for the xchen@live.no account with Trello
	- Board name
	- List name

To compile the program, the following development libraries are needed:
- json-c
- libcurl
- libsanitizer

In addition, the following programs are needed:
- a C compiler
- make
- pkgconf
- valgrind if you use 'make run'

When compiling, the following options are enabled in *Makefile*, to detect memory errors and undefined behaviors:
- `-fsanitize=address`
- `-fsanitize=address`

To invoke Valgrind when running the program, use
```
make run
```