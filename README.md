# Meow

THE BEST PROGRAMMING LANGUAGE
CEL MAI BUN LIMBAJ THE PROGRAMARE

## Build and run

    g++ -std=c++17 -O2 -pthread -o meow meow.cpp
    ./meow toys.meow       # run a file
    ./meow                 # start the REPL (type yeet to leave)

## Cheat sheet
    
    // comments start with two slashes

    nap x = 5                  variable
    wood nap pi = 3.14         constant
    whiskas toys = [1, 2, 3]   list
    purina stock = ("a": 1)    dict   (empty dict: (:))
    x += 1                     also -=  *=  /=

    mew "hello", x             print (several things are joined with spaces)
    sniff answer               read a line of input (numbers become numbers)

    alpha x > 3:               if
        mew "big"
    beta alpha x > 1:          else if
        mew "medium"
    beta:                      else
        mew "small"

    tung x > 0:                while loop
        x -= 1
    rizz 3 as i:               repeat 3 times (i counts from 0)
        mew i
    rizz toy in toys:          for each (lists, text, dict keys)
        mew toy
    break / continue

    roger add(a, b):           function
        purr a + b             return

    sheba Cat:                 class
        nap name = "Roger"
        roger init(n):
            self.name = n
        roger speak():
            mew self.name, "says meow"

    sigma Whiskers:            entry point (runs after everything above)
        nap c = Cat("Whiskers")
        c.speak()

    eat "tools.meow"           import another file
    yeet                       exit the program (yeet 2 sets the exit code)

Blocks are a line ending in `:` followed by indented lines. One tab counts as
4 spaces, so tabs and spaces both work. Values: numbers, text, true, false,
nothing, lists, dicts. Operators: + - * / % == != < > <= >= and or not.

Built-ins: len push pop keys values has str num type range abs floor round
sqrt upper lower rand sahur

Errors look like:

    hiss! Whiskers, line 7: you tried to add a Cat to a number
