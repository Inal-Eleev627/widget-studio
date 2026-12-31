# desktop-spaces Specification

## Purpose
Пространства дают быстрый доступ к группам файлов на рабочем столе Windows. Студия настраивает независимые капли, каждая из которых раскрывается под указателем и прекращает отрисовку после завершения движения.

## Requirements

### Requirement: Семейство пространств

Редактор SHALL объединять капли в семействе «Пространства» и показывать выбранный экземпляр через общий рендерер.

#### Scenario: Правка пространства

- **WHEN** пользователь выбирает каплю и меняет её вид
- **THEN** предпросмотр отражает изменение, а применение сохраняет его отдельно от других экземпляров

### Requirement: Файлы

Each space SHALL store newly dropped files in a stable directory according to Windows Shell transfer semantics. Existing references and explicitly added references SHALL remain in place.

#### Scenario: Первая ссылка

- **WHEN** a user explicitly adds their first real reference
- **THEN** it replaces the sample items and survives a restart

#### Scenario: Explorer drop

- **WHEN** a user drags files to a space
- **THEN** the Shell negotiates move, copy or link using the source, destination and modifier keys

#### Scenario: Loading old configurations

- **WHEN** an existing configuration is opened
- **THEN** references remain at their original locations and real items use Windows display names

### Requirement: Капля на рабочем столе

Виджет SHALL раскрывать значки по наведению, собирать их в сетку и сворачиваться при уходе без постоянной перерисовки.

#### Scenario: Статическое состояние

- **WHEN** анимация завершилась и внешних изменений нет
- **THEN** не запрашиваются новые кадры

#### Scenario: Оптика

- **WHEN** отображается свёрнутое пространство
- **THEN** силуэты рассеяны и размыты, подписи скрыты, за пределами капли фон прозрачен

### Requirement: Desktop interaction

The runtime SHALL separate selection from activation and support keyboard, clipboard and context commands.

#### Scenario: Select then activate

- **WHEN** a file is clicked once
- **THEN** it is selected and only a double click or explicit open command activates it

### Requirement: Space management

Each space row SHALL expose rename, duplicate and delete commands.

#### Scenario: Duplicate a space

- **WHEN** a user duplicates a space
- **THEN** the new space has its own identity and position and inherits the appearance and item references of the original

### Requirement: Staged visual designer

The editor SHALL cache frames while resizing and edit only widget appearance. A new, changed or applied space SHALL have a distinct status. Changes SHALL reach the desktop only on Apply.

#### Scenario: Draft preview

- **WHEN** a user configures a new widget and moves the pointer through the preview
- **THEN** it expands and collapses in the editor without creating a desktop widget or modifying files

### Requirement: Independent poses

Each pose SHALL support independent size, outline and title styling. Users SHALL be able to choose a custom tint.

#### Scenario: Save appearance

- **WHEN** the user applies custom appearance
- **THEN** the runtime uses the configured geometry and caption settings for each pose and the same settings survive restart

### Requirement: Desktop positioning

The runtime SHALL provide a drag handle above the collapsed content and keep the expanded shape inside the monitor work area.

#### Scenario: Near a corner

- **WHEN** a collapsed space is placed against two edges and expands
- **THEN** it grows toward available space and returns to the saved collapsed position

### Requirement: Desktop icon sizing and navigation
The studio SHALL offer fixed icon sizing by default, desktop size presets and adaptive sizing. Overflow SHALL be reachable with the mouse wheel and indicated along the right edge.

#### Scenario: Overflow
- **WHEN** a user scrolls inside an expanded space
- **THEN** the visible grid, scrollbar and file actions target the same items

### Requirement: Precise appearance controls
The studio SHALL support bounded typed values and circular, square, triangular, diamond, pentagonal and hexagonal presets for both poses.

#### Scenario: Typed value
- **WHEN** the user commits a number outside a slider range
- **THEN** the nearest supported value becomes the new draft value

### Requirement: Localized controls
The applications SHALL show a branded icon and the studio SHALL place language selection next to Help.

#### Scenario: Language switch
- **WHEN** the user chooses English or Russian
- **THEN** the editor and running widget interface update without restarting or applying any drafts

### Requirement: Local icon placement
Dragging an icon within its own space SHALL edit layout without invoking a Shell transfer into its source folder. The saved position SHALL be used for drawing and hit testing.

#### Scenario: Move a shortcut left
- **WHEN** a user drops a shortcut on free water inside the source space
- **THEN** its position changes, the file remains untouched and the new position survives reload

#### Scenario: Return after leaving
- **WHEN** a drag crosses the edge and returns to its source
- **THEN** the source handles it locally and does not send the drop to its own folder

### Requirement: Upgrade running spaces on editor launch
A newer portable editor SHALL replace older running Widget Studio components without changing the saved configuration or starting previously stopped widgets.

#### Scenario: An older runtime is active
- **WHEN** a complete newer package is launched with or without the older editor open
- **THEN** the older runtime exits normally and one runtime from the new package resumes the applied spaces

#### Scenario: Old editor has pending changes
- **WHEN** the user cancels the normal close prompt
- **THEN** the editor and its runtime stay active and the new instance exits

#### Scenario: Repeat launch or older package
- **WHEN** the editor is already running at the same or a higher version
- **THEN** the existing editor is activated without restarting its widgets

#### Scenario: Missing replacement files
- **WHEN** the incoming runtime is missing or incompatible or required assets are absent
- **THEN** the upgrade fails before the older processes are closed

### Requirement: Turn a folder into a desktop space
The Explorer command SHALL move the folder into managed storage and create a default space with its name. The space SHALL retain the original path without a file inventory.

#### Scenario: Folder already on the desktop
- **WHEN** a desktop folder is converted
- **THEN** the source disappears and current files are discoverable in the space without hiding a desktop icon

#### Scenario: Folder outside the desktop
- **WHEN** the move and convert command is used
- **THEN** the widget appears on the desktop and its data stays on the source volume

#### Scenario: Disabling the space
- **WHEN** the space is hidden or the runtime closes
- **THEN** managed data stays in storage until an explicit restore

#### Scenario: Storage permission
- **WHEN** a volume has no storage directory
- **THEN** the app creates it locally, requests Shell approval after access denial, and leaves the source untouched if approval or creation fails

#### Scenario: Reuse a volume
- **WHEN** a second folder on the same volume becomes a space
- **THEN** it uses a separate directory under the same storage parent with no cross-volume copy

#### Scenario: Restore a folder
- **WHEN** the user restores the space from its context menu
- **THEN** current contents return to the original location or to a desktop folder for a manually created space and the space record is removed

#### Scenario: Conflict
- **WHEN** the destination already exists
- **THEN** the command leaves existing files and the space intact

### Requirement: Contour-based icon layout
The visible cells SHALL follow the expanded shape, with room for icons, captions, the rim, visible title and overflow indicator. Preview and desktop SHALL agree for equal logical dimensions.

#### Scenario: Wide lower rows
- **WHEN** a triangle contains enough files for multiple rows
- **THEN** lower rows use the increasing width without crossing the sloped edges

#### Scenario: Icon size and overflow
- **WHEN** icon size changes or the shape is edited
- **THEN** capacity is recalculated and scrolling starts only if the items cannot fit

#### Scenario: Access all items
- **WHEN** the user scrolls or navigates rows with different capacities
- **THEN** all files remain reachable and drawn centers match hit testing

### Requirement: Sort a space
Users SHALL be able to sort a space by name, size, type or modification time in either direction.

#### Scenario: Refresh a sorted space
- **WHEN** items arrive or the space reloads
- **THEN** the saved order applies to the current items without moving files

### Requirement: Collections grow with their contents
Studio and the runtime SHALL support more than 16 spaces and more than 1024 items per space without a product count cap.

#### Scenario: Large folder and settings
- **WHEN** a user converts a seventeenth folder and scrolls past file 1024
- **THEN** the last item is reachable, selection spans viewports, and a save and reload preserves order and identity

#### Scenario: Invalid settings
- **WHEN** counts are invalid or the file is truncated
- **THEN** loading fails without allocating from the untrusted counts or replacing valid settings

### Requirement: Demand-driven resources
Rendering SHALL use the visible item range, bound icon cache and pending work, and release inactive resources.

#### Scenario: Scroll and close
- **WHEN** a user scrolls past the cache capacity and hides a space
- **THEN** the new viewport receives its own icons and the hidden space releases its composition layer

#### Scenario: Apply a single change
- **WHEN** an unrelated space changes
- **THEN** unaffected windows keep their selection and do not redraw

### Requirement: Desktop file tooltips

An expanded space SHALL show a native Windows tooltip for a hovered file, folder or shortcut after the system delay. The tooltip SHALL include the full display name and any available Shell details without blocking input or changing selection.

#### Scenario: Truncated label

- **WHEN** the pointer rests on an item icon or caption
- **THEN** the complete display name appears even if the Shell supplies no additional information

#### Scenario: Hover ends

- **WHEN** the item changes, the view scrolls, an interaction begins or the pointer leaves
- **THEN** the old tooltip disappears and late metadata cannot be shown for a different item

#### Scenario: Empty area

- **WHEN** the pointer is over a collapsed space, empty background or sample item
- **THEN** no file tooltip is requested

### Requirement: Collapsed desktop caption

Studio SHALL allow the collapsed name below the visible shape, independent of the expanded title and the desktop grid.

#### Scenario: Outside title

- **WHEN** a user switches from an internal title to a caption below the space
- **THEN** the preview and applied space show the styled name under its base and preserve the internal coordinates for later use

#### Scenario: Hidden title

- **WHEN** the user hides the title
- **THEN** no caption is visible or reserves space

### Requirement: Align collapsed spaces to desktop icons

A space SHALL offer persistent optional grid alignment through its desktop menu and Studio. Existing spaces SHALL initially remain free.

#### Scenario: Grid placement

- **WHEN** alignment is applied or an aligned space is released after dragging
- **THEN** the lowest point of the collapsed outline aligns with the nearest fitting desktop icon bottom center, using the midpoint of a flat edge

#### Scenario: Expand and return

- **WHEN** an aligned space expands near an edge and collapses again
- **THEN** it returns to the same aligned position and keeps its title in the work area

### Requirement: Оформление туманности

Студия SHALL сохранять выбор туманности для отдельного пространства и использовать такое же оформление в предпросмотре и на рабочем столе.

#### Scenario: Смена оформления

- **WHEN** пользователь выбирает «Туманность» и применяет изменения
- **THEN** после перезапуска сохраняются оформление, файлы и настройки, а верхняя звезда позволяет перенести свёрнутое пространство

#### Scenario: Старое пространство

- **WHEN** в настройках отсутствует выбор туманности
- **THEN** используется капля

### Requirement: Краевой поток

Туманность SHALL мягко втягивать нити от наружной стороны светящейся полосы к внутренней примерно на 16% местного радиуса, независимо от раскладки.

#### Scenario: Открытая поверхность

- **WHEN** туманность раскрыта и поток включён
- **THEN** нити проходят поперёк полосы и затухают у её внутреннего края, а внешний ореол, центр, значки и их области ввода остаются неподвижными

#### Scenario: Остановка эффекта

- **WHEN** пространство свёрнуто, окно скрыто, сила равна нулю или эффект выключен
- **THEN** поток не вызывает дополнительных перерисовок

### Requirement: Пересечения линий

Студия SHALL поддерживать самопересечения контура туманности отдельно для каждого состояния.

#### Scenario: Бесконечность

- **WHEN** пользователь рисует две пересекающиеся петли либо выбирает «Бесконечность»
- **THEN** видны обе петли и яркий узел в месте пересечения, положение узла сохраняется при повторной загрузке

### Requirement: Выбор оформления пространства

Студия SHALL предлагать Drop, Nebula, Nova и Eclipse в одном выпадающем списке, сохраняя выбор отдельно для каждого пространства.

#### Scenario: Смена стиля

- **WHEN** пользователь выбирает стиль и применяет изменения
- **THEN** предпросмотр и рабочий стол показывают выбранный стиль, сохраняя файлы и настройки пространства

#### Scenario: Старый профиль

- **WHEN** в старом профиле отсутствует новый ключ стиля
- **THEN** сохраняется прежний выбор капли или туманности

### Requirement: Солнечные стили

В раскрытом состоянии Nova и Eclipse SHALL показывать анимацию на материале, оставляя файлы и текст неподвижными.

#### Scenario: Переливы

- **WHEN** эффект включён и пространство раскрыто
- **THEN** у Nova переливаются кромка и петли плазмы, у Eclipse переливается кольцо и медленно пульсирует свечение в точке затмения

#### Scenario: Покой

- **WHEN** пространство свёрнуто, скрыто, сила равна нулю или эффект отключён
- **THEN** анимация не требует постоянных перерисовок

#### Scenario: Сходство с галереей

- **WHEN** контрольные кадры наложены на оценку исходного фона в масштабе 1:1
- **THEN** сходство RGB видимого материала с референсом без заголовка и файлов составляет не менее 98 процентов в каждом состоянии

### Requirement: Фиксированная форма солнечных стилей

Студия SHALL скрывать вкладку «Форма» для Nova и Eclipse.

#### Scenario: Смена стиля с пользовательским контуром

- **WHEN** пользователь переходит от «Капли» или «Туманности» к Nova либо Eclipse
- **THEN** оба состояния и сетка файлов используют штатную форму солнечного стиля, а при возврате доступны сохранённые контуры

### Requirement: Движение солнечных линий

Раскрытые Nova и Eclipse SHALL плавно менять форму энергетических линий при включённом эффекте с ненулевой силой, сохраняя неподвижность файлов и заголовка.

#### Scenario: Изменение формы

- **WHEN** сравниваются фазы через шесть секунд
- **THEN** петли Nova меняют изгиб в разных секторах, а у Eclipse смещаются тонкие золотые полосы при стабильном положении диска и пульсации блика

#### Scenario: Пустое пространство

- **WHEN** раскрыто пространство без файлов
- **THEN** внутри обоих дисков нет прямоугольной подложки и верхние дуги Nova заканчиваются без прямого среза

#### Scenario: Повторные кадры

- **WHEN** меняется фаза анимации
- **THEN** отрисовка повторно использует подготовленный материал, не читая исходное изображение с диска и не создавая текстуры для каждого кадра

### Requirement: Галерея туманностей

Студия SHALL предлагать исходную туманность и пять новых форм вместо геометрических шаблонов в разделе Nebula.

#### Scenario: Раздельное оформление

- **WHEN** пользователь выбирает разные формы в двух состояниях и применяет изменения
- **THEN** closedNebula и openNebula сохраняются независимо, неизвестные и отсутствующие значения означают Classic, а отрисовка и сетка учитывают выбранную форму

#### Scenario: Восстановление свободного контура

- **WHEN** пользователь рисует туманность, выбирает бесконечность или сбрасывает форму
- **THEN** только редактируемое состояние возвращается к обработке обычного контура

#### Scenario: Визуальная проверка

- **WHEN** проверяются свёрнутый вид и фазы втягивания на чёрном фоне в исходном масштабе
- **THEN** каждая из пяти форм сохраняет не менее 98 процентов сходства RGB с соответствующим сгенерированным референсом по светящимся пикселям без системных подписей

### Requirement: Волны на поверхности Nova

Раскрытая Nova SHALL при включённом движении создавать, поднимать и полностью гасить отдельные плазменные петли в разных секторах.

#### Scenario: Отсутствие неподвижной копии

- **WHEN** отслеживается внешний участок короны при ненулевой интенсивности
- **THEN** крупная волна исчезает с этого участка и появляется в другом, диск и содержимое остаются на месте

#### Scenario: Статичный режим

- **WHEN** движение отключено или его сила равна нулю
- **THEN** исходное изображение Nova сохраняет статичные петли и не требует обновлений

### Requirement: Непрерывное раскрытие у края рабочего стола

При раскрытии и сворачивании пространство SHALL оставаться видимым и плавно перемещаться между сохранённым и вписанным центрами вместе с изменением размера. Раскрытые пространства SHALL отображаться выше свёрнутых независимо от закрепления позиции.

#### Scenario: Одновременный переход двух затмений

- **WHEN** у верхней границы одно затмение сворачивается, а другое раскрывается рядом с правой границей
- **THEN** после выбора порядка окон при смене состояния промежуточные кадры его сохраняют, изображение и область ввода следуют за центром, а при закрытии восстанавливается исходная позиция

#### Scenario: Перекрытие с закреплённым соседом

- **WHEN** раскрытое пространство пересекается со свёрнутым при раскрытии, сворачивании соседа или применении его настроек в студии
- **THEN** в общей области видно содержимое раскрытого пространства и щелчки получает оно
- **AND** свёрнутая часть за его контуром остаётся доступной на рабочем столе

### Requirement: Закрепление позиции пространства

Пространство SHALL сохранять отдельный флаг закрепления, доступный в контекстном меню и на вкладке «Движение».

#### Scenario: Заблокировано только перемещение самого пространства

- **WHEN** пользователь закрепляет пространство
- **THEN** перетаскивание свёрнутого пространства, верхней части раскрытого или фона с Alt не меняет позицию, а выделение и перемещение файлов остаются доступны

### Requirement: Раскрытие по щелчку

Каждое пространство SHALL поддерживать сохраняемый режим раскрытия по щелчку через меню и вкладку «Движение». Симуляция использует ту же зону сворачивания.

#### Scenario: Щелчок по верхней части

- **WHEN** режим включён и пользователь щёлкает по свёрнутой форме
- **THEN** пространство раскрывается и остаётся открытым при уходе курсора и щелчках снаружи, по файлам или в центре
- **AND** щелчок по свободной верхней четверти внутри формы сворачивает пространство

#### Scenario: Просмотр файлов в двух пространствах

- **WHEN** пользователь раскрывает два пространства по щелчку и выбирает файлы по очереди
- **THEN** оба остаются раскрытыми, а щелчок по верхнему краю одного не сворачивает второе

#### Scenario: Совместимость с предыдущими настройками

- **WHEN** профиль не содержит новых параметров
- **THEN** пространство можно перемещать, оно раскрывается при наведении и сворачивается при уходе курсора

### Requirement: Stable positions on the primary display

The runtime SHALL preserve screen positions and input targets on an unchanged primary monitor when another monitor disconnects.

#### Scenario: Explorer moves its desktop after display notification

- **WHEN** the virtual desktop origin changes after the display notification
- **THEN** expanded and collapsed spaces on the unchanged primary display retain their screen positions and hit targets
- **AND** the runtime preserves stacking and does not write new positions to the profile

### Requirement: Reversible display fitting

The runtime SHALL fit a space to its current work area without replacing its saved center. Automatically placed spaces SHALL follow the primary work area.

#### Scenario: Temporarily reduce resolution or change scaling

- **WHEN** a resolution or DPI change constrains the space and the original settings are restored
- **THEN** the space returns to its previous position and size while retaining its open state
- **AND** applying unchanged settings while constrained keeps the same window

#### Scenario: A connected display changes origin

- **WHEN** a connected secondary monitor moves within the virtual screen
- **THEN** the runtime adjusts the requested center by the monitor origin change before fitting the space

### Requirement: Start widgets with Windows

Studio SHALL provide a global Start with Windows switch, enabled by default for the current Windows user.

#### Scenario: First normal editor launch

- **WHEN** a complete package opens the editor for the first time
- **THEN** Windows sign-in is configured to launch WidgetRuntime.exe without opening the editor
- **AND** subsequent launches from a moved package update the enabled command

#### Scenario: Change the preference

- **WHEN** the user switches startup off or on, including with no spaces
- **THEN** the change takes effect immediately without applying space edits
- **AND** reopening Studio preserves the choice

#### Scenario: Registration fails

- **WHEN** Windows rejects a change
- **THEN** Studio reports the failure and does not show the requested change as successful
