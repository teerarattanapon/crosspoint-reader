# Architecture State
- src/activities/: ActivityManager + home, reader, settings, network, browser, boot_sleep, games (TRETIS, Sudoku, Cat Run, high scores).
- Game saves/scores: src/*SaveStore / *ScoreStore on SD. Settings: CrossPointSettings + JsonSettingsIO.
- Thai: lib/Epub (ParsedText, ChapterHtmlSlimParser), ThaiWordBreaker (DAWG), lib/GfxRenderer combining marks.
- i18n: lib/I18n/translations/{english,thai}.yaml.
