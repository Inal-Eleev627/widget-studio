#pragma once
#include <filesystem>

namespace studio::ui {
// Language changes and screen painting run on the UI thread in each process.
inline bool english = false;
inline constexpr unsigned language_message = 0x8000 + 81;
struct Text {
    const wchar_t* russian;
    const wchar_t* english_text;
    const wchar_t* operator()() const { return english ? english_text : russian; }
};
bool load_language(const std::filesystem::path& file);
bool save_language(const std::filesystem::path& file, bool use_english);
std::filesystem::path language_path();
void use_language(bool use_english);

inline constexpr Text selected{L"Выбрано объектов — ", L"Items selected — "};
inline constexpr Text confirm_delete{L"Удалить с диска?\n\n", L"Delete from disk?\n\n"};
inline constexpr Text delete_warning{
    L"\n\nДля ссылок на внешние файлы будет удалён сам файл. Для ярлыков — только ярлык.",
    L"\n\nDeleting an external reference deletes the original file. Deleting a shortcut removes only the "
    L"shortcut."};
inline constexpr Text delete_files{L"Удаление файлов", L"Delete files"};
inline constexpr Text permanent_question{L"Удалить выбранные объекты без возможности восстановления?",
                                         L"Permanently delete the selected items?"};
inline constexpr Text permanent_title{L"Удаление без восстановления", L"Permanent deletion"};
inline constexpr Text starter{L"Студия", L"Studio"};
inline constexpr Text personal{L"Личное", L"Personal"};
inline constexpr Text projects{L"Проекты", L"Projects"};
inline constexpr Text brief{L"Бриф", L"Brief"};
inline constexpr Text mountains{L"Горы.jpg", L"Mountains.jpg"};
inline constexpr Text house{L"Дом.png", L"House.png"};
inline constexpr Text estimate{L"Смета", L"Budget"};
inline constexpr Text sketch{L"Эскиз.pdf", L"Sketch.pdf"};
inline constexpr Text sea{L"Море.mp4", L"Sea.mp4"};
inline constexpr Text drop_here{L"Перетащите файлы сюда", L"Drop files here"};
inline constexpr Text open_error{L"Не удалось открыть файл", L"Could not open file"};
inline constexpr Text new_folder{L"Новая папка", L"New folder"};
inline constexpr Text folder_prefix{L"Новая папка (", L"New folder ("};
inline constexpr Text open_folder{L"Открыть папку пространства", L"Open space folder"};
inline constexpr Text paste{L"Вставить\tCtrl+V", L"Paste\tCtrl+V"};
inline constexpr Text paste_link{L"Вставить ярлык\tCtrl+Shift+V", L"Paste shortcut\tCtrl+Shift+V"};
inline constexpr Text create_folder{L"Создать папку\tCtrl+Shift+N", L"New folder\tCtrl+Shift+N"};
inline constexpr Text refresh{L"Обновить\tF5", L"Refresh\tF5"};
inline constexpr Text lock_position{L"Закрепить позицию", L"Lock position"};
inline constexpr Text open_on_click{L"Раскрывать по щелчку", L"Expand on click"};
inline constexpr Text click_open_hint{L"Щёлкните по форме, чтобы раскрыть.", L"Click the shape to expand it."};
inline constexpr Text click_close_hint{L"Чтобы свернуть, нажмите у верхнего края.", L"Click inside the top edge to collapse."};
inline constexpr Text move_hint{L"Потяните за верхнюю часть формы.", L"Drag the top of the shape to move it."};
inline constexpr Text lock_hint{L"Файлы можно перемещать как обычно.", L"You can still move files."};
inline constexpr Text snap_grid{L"Привязать к сетке значков", L"Snap to desktop icon grid"};
inline constexpr Text grid_hint{L"По нижнему краю свёрнутой формы", L"Align the base of the collapsed shape"};
inline constexpr Text below_title{L"Название под фигурой", L"Title below shape"};
inline constexpr Text below_hint{L"По центру под нижним краем", L"Centered under the base"};
inline constexpr Text open_studio{L"Открыть студию", L"Open Studio"};
inline constexpr Text quit{L"Закрыть виджеты", L"Exit widgets"};
inline constexpr Text tray_tip{L"Widget Studio — пространства рабочего стола",
                               L"Widget Studio — Desktop spaces"};
inline constexpr Text copy_suffix{L" — копия", L" — copy"};
inline constexpr Text numbered_copy{L" — копия ", L" — copy "};
inline constexpr Text space_prefix{L"Пространство ", L"Space "};
inline constexpr Text integer_only{L"Введите целое число", L"Enter a whole number"};
inline constexpr Text desktop_icons{L"Как на рабочем столе", L"Match desktop"};
inline constexpr Text small_icons{L"Мелкие", L"Small"};
inline constexpr Text medium_icons{L"Средние", L"Medium"};
inline constexpr Text large_icons{L"Крупные", L"Large"};
inline constexpr Text adaptive_icons{L"Адаптивные", L"Adaptive"};
inline constexpr Text demo{L"Предпросмотр · демо-файлы", L"Preview · sample files"};
inline constexpr Text rest{L"В покое", L"Collapsed"};
inline constexpr Text expanded{L"Раскрыто", L"Expanded"};
inline constexpr Text simulate{L"Симуляция", L"Simulate"};
inline constexpr Text my_widgets{L"Мои виджеты", L"My widgets"};
inline constexpr Text spaces{L"ПРОСТРАНСТВА", L"SPACES"};
inline constexpr Text draft{L"Новое", L"New"};
inline constexpr Text changed{L"Есть изменения", L"Pending changes"};
inline constexpr Text applied{L"Применено", L"Applied"};
inline constexpr Text add{L"＋  Добавить виджет", L"＋  Add widget"};
inline constexpr Text help{L"Помощь", L"Help"};
inline constexpr Text no_spaces{L"Пространств пока нет", L"No spaces yet"};
inline constexpr Text create_drop{L"Создать каплю", L"Create a drop"};
inline constexpr Text apply{L"Применить", L"Apply"};
inline constexpr Text drop{L"Капля", L"Drop"};
inline constexpr Text nebula{L"Туманность", L"Nebula"};
inline constexpr Text nova{L"Нова", L"Nova"};
inline constexpr Text eclipse{L"Затмение", L"Eclipse"};
inline constexpr Text cosmic_tint{L"Космический оттенок", L"Cosmic tint"};
inline constexpr Text shimmer_strength{L"Сила переливов", L"Shimmer strength"};
inline constexpr Text nova_shimmer{L"Переливы кромки", L"Corona shimmer"};
inline constexpr Text eclipse_shimmer{L"Кромка и пульсация", L"Ring and pulse"};
inline constexpr Text nova_motion_hint{L"Кромка и линии энергии переливаются.", L"The rim and energy lines shimmer."};
inline constexpr Text eclipse_motion_hint{L"Кромка сияет, свечение пульсирует.", L"The rim shimmers and the glow pulses."};
inline constexpr Text cosmic_motion{L"Космическое движение", L"Cosmic motion"};
inline constexpr Text nebula_tint{L"Оттенок туманности", L"Nebula tint"};
inline constexpr Text inward_flow{L"Втягивание по краю", L"Inward edge flow"};
inline constexpr Text star_drag{L"Потяните за звезду сверху, чтобы", L"Drag the star at the top"};
inline constexpr Text flow_strength{L"Сила потока", L"Flow strength"};
inline constexpr Text nebula_motion{L"Движение туманности", L"Nebula motion"};
inline constexpr Text space_hover_close{L"Уход курсора сворачивает пространство.",
                                        L"Move away to collapse the space."};
inline constexpr Text nebula_idle{L"Поток работает только в раскрытом виде.",
                                   L"Flow runs only while expanded."};
inline constexpr Text collapsed_drag{L"переместить свёрнутое пространство.",
                                     L"to move a collapsed space."};
inline constexpr Text nebula_classic{L"Классическая", L"Classic"};
inline constexpr Text nebula_butterfly{L"Бабочка", L"Butterfly"};
inline constexpr Text nebula_helix{L"Улитка", L"Helix"};
inline constexpr Text nebula_catseye{L"Кошачий глаз", L"Cat's Eye"};
inline constexpr Text nebula_hourglass{L"Песочные часы", L"Hourglass"};
inline constexpr Text nebula_crab{L"Краб", L"Crab"};
inline constexpr Text choose_nebula{L"Выберите туманность или контур", L"Choose a nebula or draw an outline"};
inline constexpr Text infinity{L"∞ Бесконечность", L"∞ Infinity"};
inline constexpr Text view{L"Вид", L"Style"};
inline constexpr Text motion{L"Движение", L"Motion"};
inline constexpr Text shape{L"Форма", L"Shape"};
inline constexpr Text title{L"Название", L"Title"};
inline constexpr Text tint{L"Оттенок воды", L"Water tint"};
inline constexpr Text reset{L"Сбросить", L"Reset"};
inline constexpr Text open_size{L"В раскрытом виде", L"Expanded"};
inline constexpr Text transparency{L"Прозрачность", L"Transparency"};
inline constexpr Text blur{L"Размытие", L"Blur"};
inline constexpr Text ripple{L"Рябь при наведении", L"Ripple on hover"};
inline constexpr Text icons{L"Значки", L"Icons"};
inline constexpr Text water_motion{L"Движение воды", L"Water motion"};
inline constexpr Text duration{L"Длительность", L"Duration"};
inline constexpr Text ms{L" мс", L" ms"};
inline constexpr Text hover_open{L"Наведение раскрывает пространство.",
                                 L"Hover over the space to expand it."};
inline constexpr Text hover_close{L"Уход курсора собирает каплю.", L"Move away to collapse it."};
inline constexpr Text idle{L"В покое анимация не расходует CPU.", L"Animation stops when the space is idle."};
inline constexpr Text drag_top{L"Потяните за пузырёк сверху, чтобы", L"Drag the bubble at the top"};
inline constexpr Text drag_bottom{L"переместить свёрнутую каплю.", L"to move a collapsed space."};
inline constexpr Text choose_outline{L"Выберите или нарисуйте контур", L"Choose or draw an outline"};
inline constexpr Text auto_close{L"Линия замкнётся автоматически.", L"The outline closes automatically."};
inline constexpr Text restore_drop{L"Вернуть форму капли", L"Restore drop shape"};
inline constexpr Text rename{L"Переименовать\tF2", L"Rename\tF2"};
inline constexpr Text duplicate{L"Дублировать\tCtrl+D", L"Duplicate\tCtrl+D"};
inline constexpr Text remove{L"Удалить\tDelete", L"Delete\tDelete"};
inline constexpr Text name_error{L"Имя пустое или уже используется", L"Enter a unique, nonempty name"};
inline constexpr Text test_status{L"Тест: изменения проверены", L"Test changes verified"};
inline constexpr Text save_error{L"Не удалось сохранить настройки", L"Could not save settings"};
inline constexpr Text saved{L"Сохранено. Виджеты обновлены", L"Saved. Widgets updated"};
inline constexpr Text startup_error{L"Не удалось запустить виджеты", L"Could not start widgets"};
inline constexpr Text folder_menu_error{L"Не удалось добавить команду в меню Проводника",
                                        L"Could not add the File Explorer command"};
inline constexpr Text folder_invalid{L"Выберите обычную папку с доступом на чтение и запись.",
                                     L"Choose a regular folder with read and write access."};
inline constexpr Text sort_menu{L"Сортировка", L"Sort by"};
inline constexpr Text storage_error{L"Не удалось создать каталог пространства. Исходная папка осталась на месте.",
                                    L"Could not create space storage. The original folder is still in place."};
inline constexpr Text sort_name{L"Имя", L"Name"};
inline constexpr Text sort_size{L"Размер", L"Size"};
inline constexpr Text sort_type{L"Тип элемента", L"Item type"};
inline constexpr Text sort_modified{L"Дата изменения", L"Date modified"};
inline constexpr Text ascending{L"По возрастанию",L"Ascending"};
inline constexpr Text descending{L"По убыванию",L"Descending"};
inline constexpr Text manual_order{L"Ручной порядок",L"Manual order"};
inline constexpr Text restore_folder{L"Восстановить папку…",L"Restore folder…"};
inline constexpr Text migrate_folder{L"Перенести папку в пространство",L"Move folder into space"};
inline constexpr Text confirm_restore{L"Вернуть текущие файлы в папку и убрать пространство?\n\n",
                                     L"Return current files to this folder and remove the space?\n\n"};
inline constexpr Text restore_name_error{L"Задайте пространству допустимое имя папки и примените изменения.",
                                        L"Choose a valid folder name for the space and apply the changes."};
inline constexpr Text folder_collision{
    L"Это имя уже занято. Переименуйте существующий объект и повторите попытку.",
    L"This name is already in use. Rename the existing item and try again."};
inline constexpr Text folder_move_error{L"Не удалось переместить папку. Проверьте путь, права доступа и открытые файлы.",
                                         L"Could not move the folder. Check the path, permissions and open files."};
inline constexpr Text folder_recovery{L"Перенос прерван. Проверьте исходную папку и папку пространства перед повтором.",
                                       L"Transfer interrupted. Check the source and space folders before retrying."};
inline constexpr Text package_error{
    L"Распакуйте архив целиком в новую папку. Проверьте, что WidgetStudio.exe и WidgetRuntime.exe одной версии.",
    L"Extract the complete archive to a new folder. Check that WidgetStudio.exe and WidgetRuntime.exe have the same version."};
inline constexpr Text upgrade_error{
    L"Не удалось переключить версию Widget Studio. Завершите действия в предыдущей версии и повторите запуск.",
    L"Could not switch Widget Studio versions. Finish any work in the previous version and try again."};
inline constexpr Text remove_prompt{L"Удалить пространство из студии? Файлы останутся на диске.",
                                    L"Remove this space from Studio? Your files will remain on disk."};
inline constexpr Text file_location{L"\n\nПапка с файлами:\n", L"\n\nFolder location:\n"};
inline constexpr Text remove_space{L"Удаление пространства", L"Remove space"};
inline constexpr Text kept_prefix{L"Файлы сохранены: ", L"Files kept in "};
inline constexpr Text kept_folder{L"Файлы остались в папке:\n\n",
                                  L"Your files are still in this folder:\n\n"};
inline constexpr Text kept{L"Файлы сохранены", L"Files kept"};
inline constexpr Text folder_update{L"Содержимое папки обновлено", L"Folder contents updated"};
inline constexpr Text close_question{L"Применить изменения перед закрытием?",
                                     L"Apply changes before closing?"};
inline constexpr Text ole_error{L"Не удалось инициализировать Windows OLE для работы с файлами.",
                                L"Could not initialize Windows OLE for file operations."};
inline constexpr Text show_title{L"Показывать название", L"Show title"};
inline constexpr Text font{L"Шрифт", L"Font"};
inline constexpr Text bold{L"Жирный", L"Bold"};
inline constexpr Text italic{L"Курсив", L"Italic"};
inline constexpr Text underline{L"Подчерк.", L"Underline"};
inline constexpr Text shadow_on{L"✓  Тень", L"✓  Shadow"};
inline constexpr Text shadow{L"Тень", L"Shadow"};
inline constexpr Text size{L"Размер", L"Size"};
inline constexpr Text horizontal{L"По горизонтали", L"Horizontal"};
inline constexpr Text vertical{L"По вертикали", L"Vertical"};
inline constexpr Text title_drag{L"Перетащите название в предпросмотре.", L"Drag the title in the preview."};
inline constexpr Text title_position{L"Положение задаёт центр надписи.",
                                     L"Position sets the center of the title."};
inline constexpr Text circle{L"Круг", L"Circle"};
inline constexpr Text square{L"Квадрат", L"Square"};
inline constexpr Text triangle{L"Треугольник", L"Triangle"};
inline constexpr Text diamond{L"Ромб", L"Diamond"};
inline constexpr Text pentagon{L"Пятиугольник", L"Pentagon"};
inline constexpr Text hexagon{L"Шестиугольник", L"Hexagon"};
inline constexpr Text start_with_windows{L"Запускать вместе с Windows", L"Start with Windows"};
inline constexpr Text autostart_error{L"Не удалось настроить автозапуск", L"Could not configure Windows startup"};
inline constexpr Text preference_error{L"Не удалось сохранить выбор языка",
                                       L"Could not save language preference"};
inline constexpr Text help_body{
    L"Чтобы создать каплю из папки, щёлкните папку правой кнопкой и выберите преобразование в пространство. "
    L"В Windows 11 откройте «Показать дополнительные параметры».\n\n"
    L"Правой кнопкой по пространству откройте «Сортировка» или «Восстановить папку».\n\n"
    L"Щёлкните по числу, чтобы ввести значение. Enter подтверждает ввод, Esc отменяет.\n\nНаведите курсор на "
    L"пространство и прокрутите колесо, чтобы увидеть остальные файлы.\nДля переноса потяните за "
    L"пузырёк у капли или за звезду у туманности.\n\nF2 — переименовать\nCtrl+D — дублировать\nDelete — удалить\nShift+F10 — меню "
    L"пространства\nCtrl+S — применить изменения",
    L"Right-click a folder in Explorer to convert it to a space. On Windows 11, choose Show more options.\n\n"
    L"Right-click the space for Sort by or Restore folder.\n\n"
    L"Click a number to enter a value. Press Enter to confirm or Esc to cancel.\n\nHover over the space and "
    L"use the mouse wheel to see more files.\nDrag the bubble on a drop or the star on a nebula to move it.\n\nF2 — "
    L"Rename\nCtrl+D — Duplicate\nDelete — Remove\nShift+F10 — Space menu\nCtrl+S — Apply changes"};
} // namespace studio::ui
