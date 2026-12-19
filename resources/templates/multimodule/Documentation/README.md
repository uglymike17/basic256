# {{NAME}}

Created {{DATE}} with BASIC-256.

This project is split into a main file and a module:

- `main.kbs` is the main file. **Run** always starts here, even when the
  tab you are looking at is a module.
- `Modules/greetings.kbs` holds the function `gr_hello` and the subroutine
  `gr_banner`, which `main.kbs` uses.

## Include paths start at the project folder

`include` looks for a file in the project folder first, then in the
`Modules` folder, then in the modules that come with BASIC-256. So in
`main.kbs` both of these work:

    include "greetings.kbs"
    include "Modules/greetings.kbs"

A module in your project's `Modules` folder is found before a BASIC-256
module of the same name.

Each file is included only once, however many files include it, so two
modules may both include a third one.

To try a module on its own, open it and choose **Run > Run Current File**.
