# Problem reports

**Make a Report** (the player menu's page Report) and **Report the Problem** (the page after a crash) make one zip in
the data folder and open the repository's issue form in the browser, partly filled in. The player drags the zip into the form:
a link cannot attach a file. **The game sends nothing.** The browser asks GitHub for the form by the link, though, so GitHub gets what is filled in
(Details: the PC's facts, after a crash the log's end) before the player posts. After Holyland's.

## What happens

1. The menu closes. The newest picture is written, a quick save is asked for (`port_quick_request_save_file`: not in the
   history, and no words about it), and the PC's facts are taken.
2. When the game has made the quick save, or could not within a second, a thread of its own zips everything into
   `reports/eternal-ring-report-<date>-<time>.zip`. The menu opens again and the game stands still until the player closes it
   (`port_ui_hold_at`), so nobody dies while filling in the form.
3. The zip's folder and the form open, and a notice says what to do with the two. Where no browser opens, the form's link is
   beside the zip, as `<zip>.url.txt`.

After a crash it is the page's program that makes `eternal-ring-crash-<date>-<time>.zip`: there is no picture, no quick save
and no place in the game, but `crash.txt` with the reason, and the log's end in the form as well.

## What is in the zip

| File | |
| --- | --- |
| `README.txt` | what the others are |
| `system.txt` | the build, the system, processor, memory, screens, window, sound, controllers, free space |
| `game.txt` | the stage and place, level, health and magic; the running time, memory, the disc file's name, the renderer, the graphics card and its driver |
| `crash.txt` | (after a crash) why it stopped, and the log's end |
| `settings.json` | the settings file |
| `environment.txt` | the command line, and the variables that change the game, SDL, Vulkan or a graphics driver |
| `logs/game.log`, `logs/game.prev.log` | this run's log (its first 300 lines and last 3 MB), and the one before it if it is of the last day |
| `screenshot.png` | the game's newest picture, without the menu, 720 lines at most |
| `saves/` | this game's saves on the two memory cards, the quick saves, and `quick-now.erquick` of this moment |
| `not-here.txt` | what could not be taken, and why |

Of a memory card's save only the data file goes in: its icon and its description beside it are from the disc. A save state
holds the game's memory, so none goes in. The picture is the only thing in the zip that shows the disc's data.

**Private words.** Every text, and the link, goes through `port/report/redact.cpp`: the data folder, the home folder, the
user's name, the computer's name and e-mail addresses are replaced, as in the log. A folder elsewhere stays as it is (the
disc's path in `settings.json`). The menu says what goes in before the row is pressed, and that the form is public.

## The form

`.github/ISSUE_TEMPLATE/report.yml`, which GitHub reads from the default branch only. The link fills its boxes by their ids
(`report::issue_url`): change one only with the code. A link longer than 8000 bytes is cut, the details first.

## Tests

`ER_REPORT_NO_OPEN=1` opens nothing and keeps the link beside the zip; so do a headless run and SDL's dummy driver.
`problem_report_test` has the link, the zip and what goes in; `ui_stopped_page_test` makes a crash's; `report_test` the private
words. By hand, without a window:

    ER_DATA_DIR=<folder> eternal-ring --headless --fast --no-audio --renderer soft --disc <disc> --start-stage 2
      --keys 600:player_menu,603:menu.page.report,606:menu.confirm --frames 800
