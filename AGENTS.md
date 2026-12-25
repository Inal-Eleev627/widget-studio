# Widget Studio

Use English for source identifiers, source comments, developer-facing messages, Visual Studio filters and all new Git commit messages. Keep the user interface in Russian. Do not rewrite existing commit history.

Работаем над нативной студией виджетов рабочего стола Windows. Первый виджет «Капля» раскрывает пространство с файлами и ярлыками. Качество изображения, отзывчивость и расход ресурсов имеют равный приоритет.

Перед задачей прочитай применимые правила по ссылкам. Codex и Cursor используют одни и те же файлы. Повторно читать неизменившиеся материалы в рамках сессии не требуется.

- Для любой задачи действуют [принципы разработки](.cursor/rules/development-principles.mdc), [стек и производительность](.cursor/rules/stack.mdc) и [границы архитектуры](.cursor/rules/architecture.mdc).
- Для существенного изменения поведения используй [порядок работы со спецификациями](.cursor/rules/openspec-workflow.mdc).
- Для капли сверяйся с [замыслом и макетом](docs/design/drop-space.md). При изменении отрисовки или планирования кадров смотри [методику проверки](docs/performance.md).
- Команды сборки и проверок приведены в [README](README.md). Сообщай, что проверено, где использовалась программная отрисовка и какие проверки остались.
- Коммиты создавай только по явной просьбе пользователя. Публикация в удалённом репозитории требует отдельного указания.

Обязательные SOLID, DRY, KISS и TDD перенесены из Magic Duel. [Исходный файл](docs/reference/magic-duel/development-principles.mdc) сохранён для сверки. Игровые механики, Godot и внешние пути из этой копии относятся только к игре.
