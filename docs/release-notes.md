## Version 0.0.5

A rebuilt, full-screen terminal interface.

### New
- Sidebar navigation, panels, confirmation dialogs, mouse support and four colour themes (F2)
- Dashboard, searchable and filterable student list, tabbed reports
- Downloads for Windows, Linux and macOS

### Fixed
- Restore now works with the backups the program creates
- An inactive student's roll number is no longer given to someone else
- The activity log is now written
- Enrollment report no longer divides by zero when there are no students

### Changed
- Admin passwords are stored as salted hashes instead of plain text

### Upgrading from 4.0
Put the program in the folder that holds your `students.dat` and `system_config.dat`
(or pass `--data-dir`). Both are read as they are. Passwords are converted on first
run, after which version 4 can no longer log in with that file, so keep a copy if you
may need to go back.
