# Install the tools and run your first program

**Where we are.** In lesson 1 you logged into the Pi and typed your first commands. Now you need two things that are not on the card yet: all the tools of this course, and the course files. Getting them is also your first real work in the terminal. At the end your own Pi runs its first C++ program.

## The terminal is a conversation

You type the name of a program, then its **arguments**, separated by spaces. The program runs, prints something, and the prompt comes back. The program that reads your typing is called the **shell**.

Silence is a good sign. Many commands print nothing when they have worked, and speak only when something went wrong.

These commands are enough for the whole module. You don't have to learn them today; come back to the table.

| Command | What it does |
|---|---|
| `pwd` | print the folder you are in |
| `ls`, `ls -l` | list files; `-l` adds size, owner and date |
| `cd course/code`, `cd ..`, `cd` | go into a folder, up one level, back home |
| `mkdir bench` | make a folder |
| `cp a b`, `mv a b`, `rm a` | copy, move or rename, delete (there is no recycle bin) |
| `cat file` | print a whole file |
| `less file` | page through a file; `q` leaves |
| `nano file` | edit a file; Ctrl-O then Enter saves, Ctrl-X leaves |

Three keys save a lot of typing. **Tab** completes a name, **up arrow** brings back an earlier command, and **Ctrl-C** stops a running program.

A **path** says where a file is. A path that starts with `/` begins at the top of the disk, such as `/tmp/hello_pi`. A path without it begins in the folder where you are now.

| Short form | Means |
|---|---|
| `~` | your home folder, `/home/pi` |
| `.` | the folder you are in |
| `..` | the folder above it |

To run a program from the current folder you type `./name`. For a bare name the shell searches a fixed list of folders, called **PATH**, and the folder you are in is normally not on it. `./` says "the one right here". Upper and lower case count: `Bench` and `bench` are two names.

## Install the tools

On Linux you rarely download programs from websites. `apt` fetches them from the system's own collection and installs them.

> **Key term — sudo:** put in front of a command, it runs this one command as the administrator, who is called **root** on Linux. It asks for your own password, and again you see nothing while you type. Installing software changes the whole system, so it needs `sudo`. Compiling and running your own programs does not.

Do these one at a time, and wait for the prompt after each. First, fetch the current list of what exists:

```sh
sudo apt update
```

You see lines with `Hit:` or `Get:`, and at the end how many packages can be upgraded. Now bring the system up to date:

```sh
sudo apt full-upgrade -y
```

This can take several minutes and prints a lot. Leave it alone until the prompt is back. Then restart once, so that everything new is in use:

```sh
sudo reboot
```

Your connection closes, as it should. Wait a minute and log in again from your laptop with `ssh pi@sentinel.local`. Now the tools, in one line:

```sh
sudo apt install -y build-essential cmake gdb strace valgrind git man-db manpages-dev
```

For some of them `apt` says that they are already there. That is fine, it installs the rest.

| Package | What you use it for |
|---|---|
| `build-essential` | the C++ compiler `g++` |
| `cmake` | building many programs with one command, lesson 3 |
| `gdb`, `strace`, `valgrind` | looking into running programs, lessons 4 and 6 |
| `git` | fetching the course files |
| `man-db`, `manpages-dev` | the manual, lesson 5 |

Check that they answer:

```text
pi@sentinel:~ $ g++ --version
g++ (Debian 14.2.0-19) 14.2.0
...
pi@sentinel:~ $ cmake --version
cmake version 3.31.6
...
pi@sentinel:~ $ valgrind --version
valgrind-3.24.0
```

(`...` marks lines left out here.) A slightly newer number is no problem.

| You see | What to do |
|---|---|
| `Sorry, try again.` | wrong password for `sudo`; type it again |
| `Temporary failure resolving …` | the Pi has no internet. Check cable or Wi-Fi at the router, then repeat the command |
| `… is not valid yet` | the Pi's clock is wrong. It has no battery and gets the time from the network. Wait a minute and repeat |
| `Could not get lock …` | another installation is still running. Wait until it has finished and repeat |
| `Unable to locate package` | a typing error, or `sudo apt update` was left out |

## Get the course

```sh
git clone https://github.com/mf0zz13/pi-iot-networking-cpp ~/course
```

`git` copies the whole course into the folder `~/course`. You need no account for it. It starts with `Cloning into '/home/pi/course'...`, and after a few seconds the prompt is back. Look at what you got:

```text
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ ls
check.sh
cmake
m01-pi-bench
m02-systems-cpp
m03-gpio
...
```

The prompt has changed: it always shows the folder you are in. Most commands of this course start in `~/course/code`.

If `git` says `destination path '/home/pi/course' already exists`, there is a folder of that name. Find out whether it is the course:

```sh
ls ~/course/code/check.sh
```

If the answer is that same path, you have done this step before. Go on. If it is `No such file or directory`, the folder holds something else. Put it aside with `mv ~/course ~/course-old`, which deletes nothing, and run the `git clone` line again.

The course is still growing. Before you start a new module, fetch what has changed, with `git -C ~/course pull`. Your own work in the lab folders stays. If you and the course have changed the same file, `git` says `Your local changes to the following files would be overwritten by merge`, names the file and stops. Nothing is lost, and nothing has been updated. To go on, copy your version to a safe place, take the original back, and pull again. For the lab of this module that would be:

```text
$ cd ~/course
$ cp code/m01-pi-bench/lab/starter/picat.cpp ~/picat-mine.cpp
$ git checkout code/m01-pi-bench/lab/starter/picat.cpp
$ git pull
```

The third line throws away the changes in that one file, so make sure of the copy first.

## See it in C++

Your first program asks Linux what it is running on. It is in the course files, as `m01-pi-bench/demos/hello_pi.cpp`:

```cpp
// Asks Linux which machine this program is running on.
#include <sys/utsname.h>  // uname()
#include <iostream>
#include <thread>         // hardware_concurrency()

int main() {
  utsname info{};  // a struct that Linux fills in for us
  if (uname(&info) != 0) {
    std::cerr << "uname failed\n";
    return 1;
  }
  std::cout << "host name:    " << info.nodename << "\n";
  std::cout << "system:       " << info.sysname << " " << info.release << "\n";
  std::cout << "processor:    " << info.machine << "\n";
  std::cout << "cores:        " << std::thread::hardware_concurrency() << "\n";
  std::cout << "pointer size: " << sizeof(void*) * 8 << " bits\n";
  return 0;
}
```

- `#include <sys/utsname.h>` is not standard C++. It comes with Linux and declares `uname()`. Much of this course uses headers like it.
- `utsname info{};` makes an empty struct. `uname(&info)` passes its address, and Linux fills it in. You will meet this pattern often: you provide the space, the kernel provides the content.
- `if (uname(&info) != 0)` checks the result. Linux functions report failure through their return value. They do not throw exceptions, so nobody will tell you if you forget to look.
- `std::cout` is for results, and `std::cerr` is for problems. Both appear on your screen. Lesson 3 shows why there are two.
- `return 0;` reports success to whoever started the program.

> **Coming from C#:** There is no runtime underneath this program. The compiler produces machine code for this processor, and Linux runs it directly. A program compiled on your laptop will normally not start on the Pi, because the Pi's processor speaks a different language. In this course you compile on the Pi.

## Run it

Compile it first. In `~/course/code`:

```sh
g++ -std=c++20 m01-pi-bench/demos/hello_pi.cpp -o /tmp/hello_pi
```

This takes a few seconds and prints nothing. `-o` names the finished program. Now run it:

```text
pi@sentinel:~/course/code $ /tmp/hello_pi
host name:    sentinel
system:       Linux 6.18.65+rpt-rpi-v8
processor:    aarch64
cores:        4
pointer size: 64 bits
```

Your release number may differ. The other lines should not.

| You see | What to do |
|---|---|
| `fatal error: m01-pi-bench/…: No such file or directory` | You are in another folder, or the name has a typing error. `cd ~/course/code`, then use Tab for the name. |
| `/tmp/hello_pi: No such file or directory` | It was not compiled. Look at what `g++` said. |
| `pointer size: 32 bits` | The card holds the 32-bit system. Write it again with the 64-bit one, as in lesson 1. |
| several lines with `error:` | The file was changed. Look at the first error, not at the last. |

## Change it

Make a folder for your own experiments, and work on a copy:

```text
pi@sentinel:~/course/code $ mkdir ~/bench
pi@sentinel:~/course/code $ cp m01-pi-bench/demos/hello_pi.cpp ~/bench
pi@sentinel:~/course/code $ cd ~/bench
pi@sentinel:~/bench $ nano hello_pi.cpp
```

In `nano` you move with the arrow keys. Change the text `"host name:    "` to `"my name is:   "`. Save with Ctrl-O and Enter, leave with Ctrl-X. Then compile and run the copy:

```text
pi@sentinel:~/bench $ g++ -std=c++20 hello_pi.cpp -o hello_pi
pi@sentinel:~/bench $ ./hello_pi
my name is:   sentinel
...
```

Edit, compile, run: this is the circle you will go round for the rest of the course. If you see the old text, you left out one of the three.

You can also edit on your laptop, with VS Code and its Remote-SSH extension. The files stay on the Pi. Use whichever you like; the course only shows commands.

> **Pi 4B limit:** `/tmp` is a folder for things you can lose. On this system it is kept in memory and is empty after a restart. That spares the microSD card, which wears out with every write. It also means that anything you want to keep belongs in your home folder.

> **On the bench:** Still only the Pi. If `hello_pi` runs, your compiler, the course files and your connection all work.

## Check yourself

1. Why does the install command need `sudo`, while running `/tmp/hello_pi` does not?

<details><summary>Answer</summary>Installing changes files that belong to the whole system, so only the administrator may do it. Running your own program changes nothing outside your account.</details>

2. What would happen if `uname` failed and the program did not check?

<details><summary>Answer</summary>No exception, no warning. The program would carry on and print the empty struct as if it were a real answer.</details>

3. You are in `~/bench` and type `hello_pi`. The shell answers `command not found`, although `ls` shows the file. Why?

<details><summary>Answer</summary>For a bare name the shell searches only the folders in PATH, and <code>~/bench</code> is not one of them. Type <code>./hello_pi</code>: the one in this folder.</details>

## Recap

- `sudo apt install` adds software, and `git clone` fetched the course into `~/course`.
- Paths start at `/`, at `~`, or in the folder where you are now.
- Linux functions report failure through their return value, and it is your job to look.

You compiled a program with a command that you could not have written yourself yet. Next you learn what each piece of it does, and which pieces were missing.
