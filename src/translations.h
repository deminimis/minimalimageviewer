#pragma once
#include <windows.h>

static_assert(L'é' == 0x00E9, "Source encoding corrupted: expected U+00E9.");
static_assert(L'中' == 0x4E2D, "Source encoding corrupted: expected U+4E2D.");
static_assert(L'日' == 0x65E5, "Source encoding corrupted: expected U+65E5.");
static_assert(L'Я' == 0x042F, "Source encoding corrupted: expected U+042F.");
static_assert(L'한' == 0xD55C, "Source encoding corrupted: expected U+D55C.");

enum class StrId {
    OpenImage,
    Refresh,
    CopyPath,
    CopyFilename,
    CopyFolder,
    Copy,
    Paste,
    NextImage,
    PrevImage,
    SortBy,
    SortNameAsc,
    SortNameDesc,
    SortCreatedAsc,
    SortCreatedDesc,
    SortExtensionAsc,
    SortExtensionDesc,
    SortRandom,
    SortDateAsc,
    SortDateDesc,
    SortSizeAsc,
    SortSizeDesc,
    Edit,
    RotateCW,
    RotateCCW,
    Flip,
    Crop,
    ResizeImage,
    View,
    ZoomIn,
    ZoomOut,
    ActualSize,
    Zoom200,
    Zoom300,
    ToggleZoom,
    ReadingMode,
    ReadingScrollStep,
    FitToWindow,
    FullScreen,
    Borderless,
    ToggleSlideshow,
    Save,
    SaveAs,
    SetWallpaper,
    OpenWith,
    OpenFileLocation,
    Properties,
    Preferences,
    Keybindings,
    RenameImage,
    DeleteImage,
    Exit,
    EmptyPrompt,
    Loading,
    ConfirmDelete,
    ConfirmDeleteTitle,
    NoChanges,
    WallpaperSuccess,
    Language,
    SystemDefault,

    PreferencesTitle,
    BackgroundColor,
    GreyDefault,
    Black,
    White,
    Transparent,
    TransparentDark,
    Appearance,
    Navigation,
    Behavior,
    AlwaysOnTop,
    StartFullscreen,
    SingleInstance,
    AutoRefresh,
    SmoothScaling,
    FadeAnimation,
    ShowOsd,
    ShowImageCounter,
    AskBeforeDelete,
    PreserveZoom,
    WrapAround,
    WheelNavigation,
    RegisterDefaultApp,
    DefaultZoomMode,
    AdaptiveZoom,
    Ok,
    Cancel,
    PreserveZoomBetweenImages,
    PreservePanBetweenImages,
    ShowResizePercentage,
    ResizePercentage,
    CropAspectRatio,
    FixedCropSize,
    CropFreeform,
    CropOriginal,
    ExitCrop,
    ShowToolbar,

    Count
};

inline int GetCurrentLangIndex() {
    extern int g_languageOverride;
    if (g_languageOverride >= 0 && g_languageOverride <= 14) {
        return g_languageOverride;
    }

    static int s_lang = -1;
    if (s_lang != -1) return s_lang;

    switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
    case LANG_SPANISH:    s_lang = 1; break;
    case LANG_CHINESE:    s_lang = 2; break;
    case LANG_FRENCH:     s_lang = 3; break;
    case LANG_GERMAN:     s_lang = 4; break;
    case LANG_PORTUGUESE: s_lang = 5; break;
    case LANG_JAPANESE:   s_lang = 6; break;
    case LANG_RUSSIAN:    s_lang = 7; break;
    case LANG_ITALIAN:    s_lang = 8; break;
    case LANG_KOREAN:     s_lang = 9; break;
    case LANG_UKRAINIAN:  s_lang = 10; break;
    case LANG_VIETNAMESE: s_lang = 11; break;
    case LANG_ARABIC:     s_lang = 12; break;
    case LANG_HINDI:      s_lang = 13; break;
    case LANG_POLISH:     s_lang = 14; break;
    default:              s_lang = 0; break; // English default
    }
    return s_lang;
}

// Columns: [0]=EN, [1]=ES, [2]=ZH, [3]=FR, [4]=DE, [5]=PT, [6]=JA, [7]=RU, [8]=IT, [9]=KO, [10]=UK, [11]=VI, [12]=AR, [13]=HI, [14]=PL
static const wchar_t* const g_translations[][15] = {
    /* OpenImage */          { L"Open Image", L"Abrir imagen", L"打开图像", L"Ouvrir l'image", L"Bild öffnen", L"Abrir imagem", L"画像を開く", L"Открыть изображение", L"Apri immagine", L"이미지 열기", L"Відкрити зображення", L"Mở hình ảnh", L"فتح صورة", L"छवि खोलें", L"Otwórz obraz" },
    /* Refresh */            { L"Refresh", L"Actualizar", L"刷新", L"Actualiser", L"Aktualisieren", L"Atualizar", L"更新", L"Обновить", L"Aggiorna", L"새로 고침", L"Оновити", L"Làm mới", L"تحديث", L"रीफ़्रेश करें", L"Odśwież" },
    /* CopyPath */           { L"Copy Full Path as Text", L"Copiar ruta completa como texto", L"复制完整路径为文本", L"Copier le chemin complet en texte", L"Vollständigen Pfad als Text kopieren", L"Copiar caminho completo como texto", L"フルパスをテキストとしてコピー", L"Копировать полный путь как текст", L"Copia percorso completo come testo", L"전체 경로를 텍스트로 복사", L"Копіювати повний шлях як текст", L"Sao chép đường dẫn đầy đủ dưới dạng văn bản", L"نسخ المسار الكامل كنص", L"पूरा पथ टेक्स्ट के रूप में कॉपी करें", L"Kopiuj pełną ścieżkę jako tekst" },
    /* CopyFilename */       { L"Copy Filename", L"Copiar nombre de archivo", L"复制文件名", L"Copier le nom du fichier", L"Dateinamen kopieren", L"Copiar nome do arquivo", L"ファイル名をコピー", L"Копировать имя файла", L"Copia nome file", L"파일 이름 복사", L"Копіювати ім’я файлу", L"Sao chép tên tệp", L"نسخ اسم الملف", L"फ़ाइल का नाम कॉपी करें", L"Kopiuj nazwę pliku" },
    /* CopyFolder */         { L"Copy Folder Path", L"Copiar ruta de carpeta", L"复制文件夹路径", L"Copier le chemin du dossier", L"Ordnerpfad kopieren", L"Copiar caminho da pasta", L"フォルダーのパスをコピー", L"Копировать путь к папке", L"Copia percorso cartella", L"폴더 경로 복사", L"Копіювати шлях до папки", L"Sao chép đường dẫn thư mục", L"نسخ مسار المجلد", L"फ़ोल्डर का पथ कॉपी करें", L"Kopiuj ścieżkę folderu" },
    /* Copy */               { L"Copy", L"Copiar", L"复制", L"Copier", L"Kopieren", L"Copiar", L"コピー", L"Копировать", L"Copia", L"복사", L"Копіювати", L"Sao chép", L"نسخ", L"कॉपी करें", L"Kopiuj" },
    /* Paste */              { L"Paste", L"Pegar", L"粘贴", L"Coller", L"Einfügen", L"Colar", L"貼り付け", L"Вставить", L"Incolla", L"붙여넣기", L"Вставити", L"Dán", L"لصق", L"पेस्ट करें", L"Wklej" },
    /* NextImage */          { L"Next Image", L"Siguiente imagen", L"下一张图像", L"Image suivante", L"Nächstes Bild", L"Próxima imagem", L"次の画像", L"Следующее изображение", L"Immagine successiva", L"다음 이미지", L"Наступне зображення", L"Hình ảnh tiếp theo", L"الصورة التالية", L"अगली छवि", L"Następny obraz" },
    /* PrevImage */          { L"Previous Image", L"Imagen anterior", L"上一张图像", L"Image précédente", L"Vorheriges Bild", L"Imagem anterior", L"前の画像", L"Предыдущее изображение", L"Immagine precedente", L"이전 이미지", L"Попереднє зображення", L"Hình ảnh trước", L"الصورة السابقة", L"पिछली छवि", L"Poprzedni obraz" },
    /* SortBy */             { L"Sort By", L"Ordenar por", L"排序方式", L"Trier par", L"Sortieren nach", L"Ordenar por", L"並べ替え", L"Сортировка", L"Ordina per", L"정렬 기준", L"Сортувати за", L"Sắp xếp theo", L"ترتيب حسب", L"क्रमबद्ध करें", L"Sortuj według" },
    /* SortNameAsc */        { L"Name (Ascending)", L"Nombre (Ascendente)", L"名称 (升序)", L"Nom (Croissant)", L"Name (Aufsteigend)", L"Nome (Crescente)", L"名前 (昇順)", L"Имя (по возрастанию)", L"Nome (crescente)", L"이름 (오름차순)", L"Ім'я (за зростанням)", L"Tên (Tăng dần)", L"الاسم (تصاعدي)", L"नाम (आरोही)", L"Nazwa (rosnąco)" },
    /* SortNameDesc */       { L"Name (Descending)", L"Nombre (Descendente)", L"名称 (降序)", L"Nom (Décroissant)", L"Name (Absteigend)", L"Nome (Decrescente)", L"名前 (降順)", L"Имя (по убыванию)", L"Nome (decrescente)", L"이름 (내림차순)", L"Ім'я (за спаданням)", L"Tên (Giảm dần)", L"الاسم (تنازلي)", L"नाम (अवरोही)", L"Nazwa (malejąco)" },
    /* SortCreatedAsc */    { L"Date Created (Ascending)", L"Fecha de creación (Ascendente)", L"创建日期 (升序)", L"Date de création (Croissant)", L"Erstellungsdatum (Aufsteigend)", L"Data de criação (Crescente)", L"作成日時 (昇順)", L"Дата создания (по возрастанию)", L"Data creazione (crescente)", L"만든 날짜 (오름차순)", L"Дата створення (за зростанням)", L"Ngày tạo (Tăng dần)", L"تاريخ الإنشاء (تصاعدي)", L"निर्माण तिथि (आरोही)", L"Data utworzenia (rosnąco)" },
    /* SortCreatedDesc */    { L"Date Created (Descending)", L"Fecha de creación (Descendente)", L"创建日期 (降序)", L"Date de création (Décroissant)", L"Erstellungsdatum (Absteigend)", L"Data de criação (Decrescente)", L"作成日時 (降順)", L"Дата создания (по убыванию)", L"Data creazione (decrescente)", L"만든 날짜 (내림차순)", L"Дата створення (за спаданням)", L"Ngày tạo (Giảm dần)", L"تاريخ الإنشاء (تنازلي)", L"निर्माण तिथि (अवरोही)", L"Data utworzenia (malejąco)" },
    /* SortExtensionAsc */    { L"File Extension (Ascending)", L"Extensión de archivo (Ascendente)", L"文件扩展名 (升序)", L"Extension de fichier (Croissant)", L"Dateiendung (Aufsteigend)", L"Extensão do arquivo (Crescente)", L"拡張子 (昇順)", L"Расширение файла (по возрастанию)", L"Estensione file (crescente)", L"파일 확장자 (오름차순)", L"Розширення файлу (за зростанням)", L"Phần mở rộng (Tăng dần)", L"امتداد الملف (تصاعدي)", L"फ़ाइल एक्सटेंशन (आरोही)", L"Rozszerzenie pliku (rosnąco)" },
    /* SortExtensionDesc */    { L"File Extension (Descending)", L"Extensión de archivo (Descendente)", L"文件扩展名 (降序)", L"Extension de fichier (Décroissant)", L"Dateiendung (Absteigend)", L"Extensão do arquivo (Decrescente)", L"拡張子 (降順)", L"Расширение файла (по убыванию)", L"Estensione file (decrescente)", L"파일 확장자 (내림차순)", L"Розширення файлу (за спаданням)", L"Phần mở rộng (Giảm dần)", L"امتداد الملف (تنازلي)", L"फ़ाइल एक्सटेंशन (अवरोही)", L"Rozszerzenie pliku (malejąco)" },
    /* SortRandom */    { L"Random Order", L"Orden aleatorio", L"随机顺序", L"Ordre aléatoire", L"Zufällige Reihenfolge", L"Ordem aleatória", L"ランダム順", L"Случайный порядок", L"Ordine casuale", L"무작위 순서", L"Випадковий порядок", L"Thứ tự ngẫu nhiên", L"ترتيب عشوائي", L"यादृच्छिक क्रम", L"Kolejność losowa" },
    /* SortDateAsc */        { L"Date Modified (Ascending)", L"Fecha de modificación (Ascendente)", L"修改日期 (升序)", L"Date de modification (Croissant)", L"Änderungsdatum (Aufsteigend)", L"Data de modificação (Crescente)", L"更新日時 (昇順)", L"Дата изменения (по возрастанию)", L"Data modifica (crescente)", L"수정한 날짜 (오름차순)", L"Дата зміни (за зростанням)", L"Ngày sửa đổi (Tăng dần)", L"تاريخ التعديل (تصاعدي)", L"संशोधन तिथि (आरोही)", L"Data modyfikacji (rosnąco)" },
    /* SortDateDesc */       { L"Date Modified (Descending)", L"Fecha de modificación (Descendente)", L"修改日期 (降序)", L"Date de modification (Décroissant)", L"Änderungsdatum (Absteigend)", L"Data de modificação (Decrescente)", L"更新日時 (降順)", L"Дата изменения (по убыванию)", L"Data modifica (decrescente)", L"수정한 날짜 (내림차순)", L"Дата зміни (за спаданням)", L"Ngày sửa đổi (Giảm dần)", L"تاريخ التعديل (تنازلي)", L"संशोधन तिथि (अवरोही)", L"Data modyfikacji (malejąco)" },
    /* SortSizeAsc */        { L"File Size (Ascending)", L"Tamaño de archivo (Ascendente)", L"文件大小 (升序)", L"Taille de fichier (Croissant)", L"Dateigröße (Aufsteigend)", L"Tamanho do arquivo (Crescente)", L"ファイルサイズ (昇順)", L"Размер файла (по возрастанию)", L"Dimensioni file (crescente)", L"파일 크기 (오름차순)", L"Розмір файлу (за зростанням)", L"Kích thước tệp (Tăng dần)", L"حجم الملف (تصاعدي)", L"फ़ाइल का आकार (आरोही)", L"Rozmiar pliku (rosnąco)" },
    /* SortSizeDesc */       { L"File Size (Descending)", L"Tamaño de archivo (Descendente)", L"文件大小 (降序)", L"Taille de fichier (Décroissant)", L"Dateigröße (Absteigend)", L"Tamanho do arquivo (Decrescente)", L"ファイルサイズ (降順)", L"Размер файла (по убыванию)", L"Dimensioni file (decrescente)", L"파일 크기 (내림차순)", L"Розмір файлу (за спаданням)", L"Kích thước tệp (Giảm dần)", L"حجم الملف (تنازلي)", L"फ़ाइल का आकार (अवरोही)", L"Rozmiar pliku (malejąco)" },
    /* Edit */               { L"Edit", L"Editar", L"编辑", L"Modifier", L"Bearbeiten", L"Editar", L"編集", L"Правка", L"Modifica", L"편집", L"Редагувати", L"Chỉnh sửa", L"تعديل", L"संपादित करें", L"Edytuj" },
    /* RotateCW */           { L"Rotate Clockwise", L"Girar a la derecha", L"顺时针旋转", L"Faire pivoter vers la droite", L"Im Uhrzeigersinn drehen", L"Girar no sentido horário", L"時計回りに回転", L"Повернуть по часовой", L"Ruota in senso orario", L"시계 방향 회전", L"Повернути за годинниковою", L"Xoay theo chiều kim đồng hồ", L"تدوير لليمين", L"क्लॉकवाइज़ घुमाएँ", L"Obróć w prawo" },
    /* RotateCCW */          { L"Rotate Counter-Clockwise", L"Girar a la izquierda", L"逆时针旋转", L"Faire pivoter vers la gauche", L"Gegen den Uhrzeigersinn drehen", L"Girar no sentido anti-horário", L"反時計回りに回転", L"Повернуть против часовой", L"Ruota in senso antiorario", L"반시계 방향 회전", L"Повернути проти годинникової", L"Xoay ngược chiều kim đồng hồ", L"تدوير لليسار", L"काउंटर-क्लॉकवाइज़ घुमाएँ", L"Obróć w lewo" },
    /* Flip */               { L"Flip", L"Voltear", L"水平翻转", L"Retourner", L"Spiegeln", L"Inverter", L"反転", L"Отразить", L"Capovolgi", L"대칭 이동", L"Віддзеркалити", L"Lật", L"انعكاس", L"फ्लिप", L"Przerzuć" },
    /* Crop */               { L"Crop", L"Recortar", L"裁剪", L"Rogner", L"Zuschneiden", L"Cortar", L"トリミング", L"Обрезать", L"Ritaglia", L"자르기", L"Кадрувати", L"Cắt", L"قص", L"क्रॉप", L"Przytnij" },
    /* ResizeImage */        { L"Resize Image...", L"Cambiar tamaño...", L"调整图像大小...", L"Redimensionner l'image...", L"Bildgröße ändern...", L"Redimensionar imagem...", L"画像サイズの変更...", L"Изменить размер...", L"Ridimensiona immagine...", L"이미지 크기 조정...", L"Змінити розмір...", L"Đổi kích thước...", L"تغيير حجم الصورة...", L"छवि का आकार बदलें...", L"Zmień rozmiar..." },
    /* View */               { L"View", L"Ver", L"查看", L"Affichage", L"Ansicht", L"Exibir", L"表示", L"Вид", L"Visualizza", L"보기", L"Вигляд", L"Xem", L"عرض", L"देखें", L"Widok" },
    /* ZoomIn */             { L"Zoom In", L"Acercar", L"放大", L"Zoom avant", L"Vergrößern", L"Ampliar", L"拡大", L"Увеличить", L"Ingrandisci", L"확대", L"Збільшити", L"Phóng to", L"تكبير", L"ज़ूम इन", L"Powiększ" },
    /* ZoomOut */            { L"Zoom Out", L"Alejar", L"缩小", L"Zoom arrière", L"Verkleinern", L"Reduzir", L"縮小", L"Уменьшить", L"Riduci", L"축소", L"Зменшити", L"Thu nhỏ", L"تصغير", L"ज़ूम आउट", L"Pomniejsz" },
    /* ActualSize */         { L"Actual Size (100%)", L"Tamaño real (100%)", L"原始大小 (100%)", L"Taille réelle (100%)", L"Tatsächliche Größe (100%)", L"Tamanho real (100%)", L"実際のサイズ (100%)", L"Фактический размер (100%)", L"Dimensioni reali (100%)", L"실제 크기 (100%)", L"Фактичний розмір (100%)", L"Kích thước thật (100%)", L"الحجم الفعلي (100%)", L"वास्तविक आकार (100%)", L"Rzeczywisty rozmiar (100%)" },
    /* Zoom200 */            { L"Zoom 200%", L"Zoom 200%", L"缩放 200%", L"Zoom 200%", L"Zoom 200%", L"Zoom 200%", L"ズーム 200%", L"Масштаб 200%", L"Zoom 200%", L"배율 200%", L"Масштаб 200%", L"Thu phóng 200%", L"تكبير 200%", L"ज़ूम 200%", L"Powiększenie 200%" },
    /* Zoom300 */            { L"Zoom 300%", L"Zoom 300%", L"缩放 300%", L"Zoom 300%", L"Zoom 300%", L"Zoom 300%", L"ズーム 300%", L"Масштаб 300%", L"Zoom 300%", L"배율 300%", L"Масштаб 300%", L"Thu phóng 300%", L"تكبير 300%", L"ज़ूम 300%", L"Powiększenie 300%" },
    /* ToggleZoom */         { L"Toggle Fit / Actual Size", L"Alternar entre ajuste y tamaño real", L"切换适应窗口 / 原始大小", L"Alterner entre ajustement et taille réelle", L"Zwischen Fenstergröße und tatsächlicher Größe wechseln", L"Alternar entre ajuste e tamanho real", L"ウィンドウに合わせる／実際のサイズを切り替え", L"По размеру окна / Фактический размер", L"Alterna tra adatta alla finestra e dimensioni reali", L"창에 맞추기 / 실제 크기 전환", L"За розміром вікна / Фактичний розмір", L"Chuyển giữa vừa cửa sổ và kích thước thật", L"التبديل بين ملاءمة النافذة والحجم الفعلي", L"विंडो में फ़िट और वास्तविक आकार के बीच बदलें", L"Przełącz między dopasowaniem do okna a rzeczywistym rozmiarem" },
    /* ReadingMode */        { L"Reading Mode", L"Modo de lectura", L"阅读模式", L"Mode lecture", L"Lesemodus", L"Modo de leitura", L"読書モード", L"Режим чтения", L"Modalità lettura", L"읽기 모드", L"Режим читання", L"Chế độ đọc", L"وضع القراءة", L"पठन मोड", L"Tryb czytania" },
    /* ReadingScrollStep */  { L"Reading Scroll Step", L"Paso de desplazamiento en modo de lectura", L"阅读滚动步长", L"Pas de défilement en mode lecture", L"Scrollschritt im Lesemodus", L"Passo de rolagem no modo de leitura", L"読書モードのスクロール量", L"Шаг прокрутки при чтении", L"Passo di scorrimento in modalità lettura", L"읽기 모드 스크롤 간격", L"Крок прокручування під час читання", L"Bước cuộn khi đọc", L"مقدار التمرير أثناء القراءة", L"पठन मोड में स्क्रॉल की दूरी", L"Krok przewijania w trybie czytania" },
    /* FitToWindow */        { L"Fit to Window", L"Ajustar a la ventana", L"适应窗口", L"Ajuster à la fenêtre", L"An Fenster anpassen", L"Ajustar à janela", L"ウィンドウに合わせる", L"По размеру окна", L"Adatta alla finestra", L"창에 맞추기", L"За розміром вікна", L"Vừa cửa sổ", L"ملاءمة للنافذة", L"विंडो में फ़िट करें", L"Dopasuj do okna" },
    /* FullScreen */         { L"Full Screen", L"Pantalla completa", L"全屏", L"Plein écran", L"Vollbild", L"Tela inteira", L"全画面表示", L"Во весь экран", L"Schermo intero", L"전체 화면", L"На весь екран", L"Toàn màn hình", L"ملء الشاشة", L"फ़ुल स्क्रीन", L"Pełny ekran" },
    /* Borderless */        { L"Borderless", L"Sin bordes", L"无边框", L"Sans bordure", L"Rahmenlos", L"Sem bordas", L"枠なし", L"Без рамки", L"Senza bordi", L"테두리 없음", L"Без рамки", L"Không viền", L"بلا حدود", L"बिना बॉर्डर", L"Bez obramowania" },
    /* ToggleSlideshow */    { L"Toggle Slideshow", L"Presentación", L"幻灯片放映", L"Diaporama", L"Diashow umschalten", L"Apresentação de slides", L"スライドショーの切り替え", L"Слайд-шоу", L"Presentazione", L"슬라이드 쇼 전환", L"Слайд-шоу", L"Bật/tắt trình chiếu", L"تشغيل/إيقاف عرض الشرائح", L"स्लाइड शो टॉगल करें", L"Przełącz pokaz slajdów" },
    /* Save */               { L"Save", L"Guardar", L"保存", L"Enregistrer", L"Speichern", L"Salvar", L"保存", L"Сохранить", L"Salva", L"저장", L"Зберегти", L"Lưu", L"حفظ", L"सहेजें", L"Zapisz" },
    /* SaveAs */             { L"Save As", L"Guardar como", L"另存为", L"Enregistrer sous", L"Speichern unter", L"Salvar como", L"名前を付けて保存", L"Сохранить как", L"Salva con nome", L"다른 이름으로 저장", L"Зберегти як", L"Lưu thành", L"حفظ باسم", L"इस रूप में सहेजें", L"Zapisz jako" },
    /* SetWallpaper */       { L"Set as Wallpaper", L"Establecer como fondo", L"设为桌面背景", L"Définir comme papier peint", L"Als Desktophintergrund festlegen", L"Definir como papel de parede", L"壁紙に設定", L"Сделать фоном стола", L"Imposta come sfondo", L"배경 화면으로 설정", L"Встановити як шпалери", L"Đặt làm hình nền", L"تعيين كخلفية", L"वॉलपेपर के रूप में सेट करें", L"Ustaw jako tapetę" },
    /* OpenWith */           { L"Open With…", L"Abrir con…", L"打开方式…", L"Ouvrir avec…", L"Öffnen mit…", L"Abrir com…", L"プログラムから開く…", L"Открыть с помощью…", L"Apri con…", L"연결 프로그램…", L"Відкрити за допомогою…", L"Mở bằng…", L"فتح باستخدام…", L"इससे खोलें…", L"Otwórz za pomocą…" },
    /* OpenFileLocation */   { L"Open File Location", L"Abrir ubicación del archivo", L"打开文件所在位置", L"Ouvrir l'emplacement du fichier", L"Dateispeicherort öffnen", L"Abrir local do arquivo", L"ファイルの場所を開く", L"Открыть расположение файла", L"Apri percorso file", L"파일 위치 열기", L"Відкрити розташування", L"Mở vị trí tệp", L"فتح مسار الملف", L"फ़ाइल का स्थान खोलें", L"Otwórz lokalizację pliku" },
    /* Properties */         { L"Properties...", L"Propiedades...", L"属性...", L"Propriétés...", L"Eigenschaften...", L"Propriedades...", L"プロパティ...", L"Свойства...", L"Proprietà...", L"속성...", L"Властивості...", L"Thuộc tính...", L"خصائص...", L"गुण...", L"Właściwości..." },
    /* Preferences */        { L"Preferences...", L"Preferencias...", L"首选项...", L"Préférences...", L"Einstellungen...", L"Preferências...", L"設定...", L"Настройки...", L"Preferenze...", L"기본 설정...", L"Налаштування...", L"Tùy chọn...", L"التفضيلات...", L"प्राथमिकताएं...", L"Preferencje..." },
    /* Keybindings */        { L"Keybindings...", L"Atajos de teclado...", L"快捷键设置...", L"Raccourcis clavier...", L"Tastenkombinationen...", L"Atalhos de teclado...", L"キー割り当て...", L"Горячие клавиши...", L"Tasti di scelta rapida...", L"단축키 설정...", L"Гарячі клавіші...", L"Phím tắt...", L"اختصارات لوحة المفاتيح...", L"कीबाइंडिंग...", L"Skróty klawiszowe..." },
    /* RenameImage */        { L"Rename Image", L"Renombrar imagen", L"重命名图像", L"Renommer l'image", L"Bild umbenennen", L"Renomear imagem", L"画像の名前を変更", L"Переименовать изображение", L"Rinomina immagine", L"이미지 이름 바꾸기", L"Перейменувати зображення", L"Đổi tên hình ảnh", L"إعادة تسمية الصورة", L"छवि का नाम बदलें", L"Zmień nazwę obrazu" },
    /* DeleteImage */        { L"Delete Image", L"Eliminar imagen", L"删除图像", L"Supprimer l'image", L"Bild löschen", L"Excluir imagem", L"画像を削除", L"Удалить изображение", L"Elimina immagine", L"이미지 삭제", L"Видалити зображення", L"Xóa hình ảnh", L"حذف الصورة", L"छवि हटाएं", L"Usuń obraz" },
    /* Exit */               { L"Exit", L"Salir", L"退出", L"Quitter", L"Beenden", L"Sair", L"終了", L"Выход", L"Esci", L"종료", L"Вихід", L"Thoát", L"خروج", L"बाहर निकलें", L"Zakończ" },
    /* EmptyPrompt */        { L"Drop an image here", L"Arrastra una imagen aquí", L"将图像拖到此处", L"Glissez une image ici", L"Bild hierher ziehen", L"Arraste uma imagem aqui", L"画像をここにドラッグ", L"Перетащите изображение сюда", L"Trascina qui un’immagine", L"이미지를 여기에 끌어 놓으세요", L"Перетягніть зображення сюди", L"Thả ảnh vào đây", L"أفلت صورة هنا", L"छवि यहाँ छोड़ें", L"Przeciągnij tu obraz" },
    /* Loading */            { L"Loading...", L"Cargando...", L"加载中...", L"Chargement...", L"Wird geladen...", L"Carregando...", L"読み込み中...", L"Загрузка...", L"Caricamento...", L"로딩 중...", L"Завантаження...", L"Đang tải...", L"جاري التحميل...", L"लोड हो रहा है...", L"Ładowanie..." },
    /* ConfirmDelete */      { L"Are you sure you want to delete?", L"¿Seguro que deseas eliminar?", L"确定要删除吗？", L"Voulez-vous vraiment supprimer ?", L"Möchten Sie dieses Bild wirklich löschen?", L"Tem certeza de que deseja excluir?", L"本当に削除しますか？", L"Вы уверены, что хотите удалить?", L"Sei sicuro di voler eliminare?", L"정말 삭제하시겠습니까?", L"Ви дійсно хочете видалити?", L"Bạn có chắc chắn muốn xóa không?", L"هل أنت متأكد من الحذف؟", L"क्या आप वाकई हटाना चाहते हैं?", L"Czy na pewno chcesz usunąć?" },
    /* ConfirmDeleteTitle */ { L"Confirm Delete", L"Confirmar eliminación", L"确认删除", L"Confirmer la suppression", L"Löschen bestätigen", L"Confirmar exclusão", L"削除の確認", L"Подтверждение удаления", L"Conferma eliminazione", L"삭제 확인", L"Підтвердження видалення", L"Xác nhận xóa", L"تأكيد الحذف", L"हटाने की पुष्टि करें", L"Potwierdź usunięcie" },
    /* NoChanges */          { L"No changes to save.", L"No hay cambios que guardar.", L"没有需要保存的更改。", L"Aucune modification à enregistrer.", L"Keine Änderungen zum Speichern vorhanden.", L"Nenhuma alteração para salvar.", L"保存する変更はありません。", L"Нет изменений для сохранения.", L"Nessuna modifica da salvare.", L"저장할 변경 사항이 없습니다.", L"Немає змін для збереження.", L"Không có thay đổi nào để lưu.", L"لا توجد تغييرات للحفظ.", L"सहेजने के लिए कोई परिवर्तन नहीं।", L"Brak zmian do zapisania." },
    /* WallpaperSuccess */   { L"Wallpaper set successfully.", L"Fondo de pantalla establecido correctamente.", L"已成功设为桌面背景。", L"Fond d'écran défini avec succès.", L"Hintergrundbild erfolgreich festgelegt.", L"Papel de parede definido com sucesso.", L"壁紙を正常に設定しました。", L"Фон рабочего стола успешно установлен.", L"Sfondo impostato correttamente.", L"배경 화면이 성공적으로 설정되었습니다.", L"Шпалери успішно встановлено.", L"Đã cài đặt hình nền thành công.", L"تم تعيين الخلفية بنجاح.", L"वॉलपेपर सफलतापूर्वक सेट हो गया।", L"Tapeta została ustawiona pomyślnie." },
    /* Language */           { L"Language:", L"Idioma:", L"语言:", L"Langue:", L"Sprache:", L"Idioma:", L"言語:", L"Язык:", L"Lingua:", L"언어:", L"Мова:", L"Ngôn ngữ:", L"اللغة:", L"भाषा:", L"Język:" },
    /* SystemDefault */      { L"System Default", L"Valor predeterminado del sistema", L"系统默认", L"Par défaut du système", L"Systemvorgabe", L"Padrão do Sistema", L"システムデフォルト", L"Системный по умолчанию", L"Predefinito di sistema", L"시스템 기본값", L"Системне замовчування", L"Mặc định hệ thống", L"افتراضي النظام", L"सिस्टम डिफ़ॉल्ट", L"Domyślne systemowe" },

    /* PreferencesTitle */   { L"Preferences", L"Preferencias", L"首选项", L"Préférences", L"Einstellungen", L"Preferências", L"設定", L"Настройки", L"Preferenze", L"기본 설정", L"Налаштування", L"Tùy chọn", L"التفضيلات", L"प्राथमिकताएं", L"Preferencje" },
    /* BackgroundColor */    { L"Default Background Color", L"Color de fondo predeterminado", L"默认背景颜色", L"Couleur d’arrière-plan par défaut", L"Standard-Hintergrundfarbe", L"Cor de fundo padrão", L"既定の背景色", L"Цвет фона по умолчанию", L"Colore di sfondo predefinito", L"기본 배경색", L"Колір тла за замовчуванням", L"Màu nền mặc định", L"لون الخلفية الافتراضي", L"डिफ़ॉल्ट पृष्ठभूमि रंग", L"Domyślny kolor tła" },
    /* GreyDefault */        { L"Grey (Default)", L"Gris (Predeterminado)", L"灰色（默认）", L"Gris (Par défaut)", L"Grau (Standard)", L"Cinza (Padrão)", L"グレー（既定）", L"Серый (по умолчанию)", L"Grigio (Predefinito)", L"회색 (기본값)", L"Сірий (за замовчуванням)", L"Xám (Mặc định)", L"رمادي (افتراضي)", L"धूसर (डिफ़ॉल्ट)", L"Szary (Domyślny)" },
    /* Black */              { L"Black", L"Negro", L"黑色", L"Noir", L"Schwarz", L"Preto", L"黒", L"Чёрный", L"Nero", L"검정", L"Чорний", L"Đen", L"أسود", L"काला", L"Czarny" },
    /* White */              { L"White", L"Blanco", L"白色", L"Blanc", L"Weiß", L"Branco", L"白", L"Белый", L"Bianco", L"흰색", L"Білий", L"Trắng", L"أبيض", L"सफ़ेद", L"Biały" },
    /* Transparent */        { L"Transparent", L"Transparente", L"透明", L"Transparent", L"Transparent", L"Transparente", L"透明", L"Прозрачный", L"Trasparente", L"투명", L"Прозорий", L"Trong suốt", L"شفاف", L"पारदर्शी", L"Przezroczysty" },
    /* TransparentDark */    { L"Transparent (Dark)", L"Transparente (oscuro)", L"透明（深色）", L"Transparent (sombre)", L"Transparent (dunkel)", L"Transparente (escuro)", L"透明（ダーク）", L"Прозрачный (тёмный)", L"Trasparente (scuro)", L"투명 (어두움)", L"Прозорий (темний)", L"Trong suốt (tối)", L"شفاف (داكن)", L"पारदर्शी (गहरा)", L"Przezroczysty (ciemny)" },
    /* Appearance */        { L"Appearance", L"Apariencia", L"外观", L"Apparence", L"Darstellung", L"Aparência", L"外観", L"Внешний вид", L"Aspetto", L"모양", L"Зовнішній вигляд", L"Giao diện", L"المظهر", L"दिखावट", L"Wygląd" },
    /* Navigation */        { L"Navigation", L"Navegación", L"导航", L"Navigation", L"Navigation", L"Navegação", L"ナビゲーション", L"Навигация", L"Navigazione", L"탐색", L"Навігація", L"Điều hướng", L"التنقل", L"नेविगेशन", L"Nawigacja" },
    /* Behavior */          { L"Behavior", L"Comportamiento", L"行为", L"Comportement", L"Verhalten", L"Comportamento", L"動作", L"Поведение", L"Comportamento", L"동작", L"Поведінка", L"Hành vi", L"السلوك", L"व्यवहार", L"Zachowanie" },
    /* AlwaysOnTop */        { L"Always on Top", L"Siempre visible", L"始终置顶", L"Toujours au premier plan", L"Immer im Vordergrund", L"Sempre no topo", L"常に手前に表示", L"Поверх остальных окон", L"Sempre in primo piano", L"항상 위", L"Завжди поверх інших вікон", L"Luôn ở trên cùng", L"دائمًا في المقدمة", L"हमेशा शीर्ष पर", L"Zawsze na wierzchu" },
    /* StartFullscreen */    { L"Start in full screen", L"Iniciar en pantalla completa", L"以全屏模式启动", L"Démarrer en plein écran", L"Im Vollbild starten", L"Iniciar em tela inteira", L"全画面で起動", L"Запускать в полноэкранном режиме", L"Avvia a schermo intero", L"전체 화면으로 시작", L"Запускати на весь екран", L"Khởi động toàn màn hình", L"البدء بملء الشاشة", L"फ़ुल स्क्रीन में प्रारंभ करें", L"Uruchamiaj na pełnym ekranie" },
    /* SingleInstance */     { L"Enforce single instance", L"Permitir solo una instancia", L"仅允许运行一个实例", L"Limiter à une seule instance", L"Nur eine Instanz zulassen", L"Permitir apenas uma instância", L"単一インスタンスに制限", L"Разрешить только один экземпляр", L"Consenti una sola istanza", L"단일 인스턴스만 허용", L"Дозволити лише один екземпляр", L"Chỉ cho phép một phiên bản", L"السماح بنسخة واحدة فقط", L"केवल एक इंस्टेंस की अनुमति दें", L"Zezwalaj tylko na jedną instancję" },
    /* AutoRefresh */        { L"Auto Refresh (Reload if file changes)", L"Actualización automática (recargar si cambia el archivo)", L"自动刷新（文件更改时重新加载）", L"Actualisation automatique (recharger si le fichier change)", L"Automatisch aktualisieren (bei Dateiänderung neu laden)", L"Atualização automática (recarregar se o arquivo mudar)", L"自動更新（ファイル変更時に再読み込み）", L"Автообновление (при изменении файла)", L"Aggiornamento automatico (ricarica se il file cambia)", L"자동 새로 고침 (파일 변경 시 다시 로드)", L"Автооновлення (якщо файл змінено)", L"Tự động làm mới (tải lại khi tệp thay đổi)", L"تحديث تلقائي (إعادة التحميل عند تغيير الملف)", L"स्वतः रीफ़्रेश (फ़ाइल बदलने पर पुनः लोड करें)", L"Automatyczne odświeżanie (po zmianie pliku)" },
    /* SmoothScaling */      { L"Smooth Scaling (Interpolation)", L"Escalado suave (Interpolación)", L"平滑缩放（插值）", L"Mise à l’échelle lissée (Interpolation)", L"Glatte Skalierung (Interpolation)", L"Dimensionamento suave (Interpolação)", L"滑らかな拡大縮小（補間）", L"Сглаженное масштабирование (Интерполяция)", L"Ridimensionamento uniforme (Interpolazione)", L"부드러운 크기 조정 (보간)", L"Плавне масштабування (Інтерполяція)", L"Thu phóng mượt (Nội suy)", L"تحجيم سلس (استيفاء)", L"सुगम स्केलिंग (इंटरपोलेशन)", L"Płynne skalowanie (Interpolacja)" },
    /* FadeAnimation */      { L"Enable Image Fade Animation", L"Activar animación de fundido", L"启用图像淡入动画", L"Activer l’animation de fondu", L"Bild-Einblendanimation aktivieren", L"Ativar animação de transição", L"画像のフェードアニメーションを有効化", L"Включить плавное появление изображения", L"Attiva animazione dissolvenza", L"이미지 페이드 애니메이션 사용", L"Увімкнути плавну появу зображення", L"Bật hiệu ứng mờ dần", L"تمكين تأثير تلاشي الصورة", L"छवि फ़ेड एनीमेशन सक्षम करें", L"Włącz animację zanikania obrazu" },
    /* ShowOsd */            { L"Show Image Info Overlay (OSD)", L"Mostrar información de imagen (OSD)", L"显示图像信息叠加层（OSD）", L"Afficher les informations sur l’image (OSD)", L"Bildinformationen einblenden (OSD)", L"Mostrar informações da imagem (OSD)", L"画像情報オーバーレイを表示（OSD）", L"Показывать сведения об изображении (OSD)", L"Mostra informazioni immagine (OSD)", L"이미지 정보 오버레이 표시 (OSD)", L"Показувати інформацію про зображення (OSD)", L"Hiện thông tin hình ảnh (OSD)", L"إظهار معلومات الصورة (OSD)", L"छवि जानकारी ओवरले दिखाएं (OSD)", L"Pokaż informacje o obrazie (OSD)" },
    /* ShowImageCounter */   { L"Show Image Counter", L"Mostrar contador de imágenes", L"显示图像计数器", L"Afficher le compteur d’images", L"Bildzähler anzeigen", L"Mostrar contador de imagens", L"画像カウンターを表示", L"Показывать счётчик изображений", L"Mostra contatore immagini", L"이미지 카운터 표시", L"Показувати лічильник зображень", L"Hiện bộ đếm ảnh", L"إظهار عدّاد الصور", L"छवि काउंटर दिखाएँ", L"Pokaż licznik obrazów" },
    /* AskBeforeDelete */    { L"Ask before deleting", L"Preguntar antes de eliminar", L"删除前询问", L"Demander avant la suppression", L"Vor dem Löschen nachfragen", L"Perguntar antes de excluir", L"削除前に確認", L"Спрашивать перед удалением", L"Chiedi prima di eliminare", L"삭제하기 전에 확인", L"Запитувати перед видаленням", L"Hỏi trước khi xóa", L"السؤال قبل الحذف", L"हटाने से पहले पूछें", L"Pytaj przed usunięciem" },
    /* PreserveZoom */       { L"Preserve zoom on resize/fullscreen", L"Conservar zoom al redimensionar o usar pantalla completa", L"调整大小或全屏时保留缩放", L"Conserver le zoom lors du redimensionnement/plein écran", L"Zoom bei Größenänderung/Vollbild beibehalten", L"Preservar zoom ao redimensionar/tela inteira", L"サイズ変更・全画面時にズームを維持", L"Сохранять масштаб при изменении размера/полном экране", L"Mantieni zoom al ridimensionamento/schermo intero", L"크기 조정/전체 화면에서 확대 유지", L"Зберігати масштаб при зміні розміру/повному екрані", L"Giữ mức thu phóng khi đổi kích thước/toàn màn hình", L"الحفاظ على التكبير عند تغيير الحجم/ملء الشاشة", L"आकार बदलने/फ़ुल स्क्रीन पर ज़ूम बनाए रखें", L"Zachowaj powiększenie przy zmianie rozmiaru/pełnym ekranie" },
    /* WrapAround */         { L"Wrap around at first/last image", L"Volver al inicio/fin al llegar a la primera/última imagen", L"到达第一张/最后一张图片时循环", L"Boucler au début/à la fin", L"Beim ersten/letzten Bild zum anderen Ende wechseln", L"Recomeçar ao chegar à primeira/última imagem", L"最初/最後の画像で折り返す", L"Зацикливать просмотр изображений", L"Navigazione ciclica tra prima e ultima immagine", L"첫/마지막 이미지에서 순환", L"Зациклювати перегляд зображень", L"Quay vòng khi đến ảnh đầu tiên/cuối cùng", L"التكرار عند أول/آخر صورة", L"पहली/आखिरी छवि पर चक्रीय नेविगेशन", L"Przewijaj w pętli" },
    /* WheelNavigation */   { L"Use mouse wheel to switch images", L"Cambiar de imagen con la rueda del ratón", L"使用鼠标滚轮切换图像", L"Changer d’image avec la molette", L"Mit dem Mausrad zwischen Bildern wechseln", L"Trocar de imagem com a roda do rato", L"マウスホイールで画像を切り替える", L"Переключать изображения колёсиком мыши", L"Cambia immagine con la rotellina del mouse", L"마우스 휠로 이미지 전환", L"Перемикати зображення коліщатком миші", L"Dùng con lăn chuột để chuyển ảnh", L"استخدام عجلة الماوس للتنقل بين الصور", L"माउस व्हील से छवियाँ बदलें", L"Zmieniaj obrazy kółkiem myszy" },
    /* RegisterDefaultApp */ { L"Register as Default App (Portable)", L"Registrar como aplicación predeterminada (Portátil)", L"注册为默认应用（便携版）", L"Enregistrer comme application par défaut (Portable)", L"Als Standard-App registrieren (Portable)", L"Registrar como aplicativo padrão (Portátil)", L"既定のアプリとして登録（ポータブル）", L"Зарегистрировать как приложение по умолчанию (Портативная версия)", L"Registra come app predefinita (Portatile)", L"기본 앱으로 등록 (포터블)", L"Зареєструвати як програму за замовчуванням (Портативна)", L"Đăng ký làm ứng dụng mặc định (Di động)", L"التسجيل كتطبيق افتراضي (محمول)", L"डिफ़ॉल्ट ऐप के रूप में पंजीकृत करें (पोर्टेबल)", L"Zarejestruj jako aplikację domyślną (Przenośna)" },
    /* DefaultZoomMode */    { L"Default Zoom Mode", L"Modo de zoom predeterminado", L"默认缩放模式", L"Mode de zoom par défaut", L"Standard-Zoommodus", L"Modo de zoom padrão", L"既定のズームモード", L"Режим масштаба по умолчанию", L"Modalità zoom predefinita", L"기본 확대/축소 모드", L"Режим масштабу за замовчуванням", L"Chế độ thu phóng mặc định", L"وضع التكبير الافتراضي", L"डिफ़ॉल्ट ज़ूम मोड", L"Domyślny tryb powiększenia" },
    /* AdaptiveZoom */        { L"Fit to Window (up to 100%)", L"Ajustar a la ventana (hasta el 100 %)", L"适应窗口（最高 100%）", L"Ajuster à la fenêtre (jusqu’à 100 %)", L"An Fenster anpassen (bis 100 %)", L"Ajustar à janela (até 100%)", L"ウィンドウに合わせる（最大100%）", L"По размеру окна (до 100%)", L"Adatta alla finestra (fino al 100%)", L"창에 맞추기 (최대 100%)", L"За розміром вікна (до 100%)", L"Vừa cửa sổ (tối đa 100%)", L"ملاءمة للنافذة (حتى 100%)", L"विंडो में फ़िट करें (100% तक)", L"Dopasuj do okna (do 100%)" },
    /* Ok */                 { L"OK", L"Aceptar", L"确定", L"OK", L"OK", L"OK", L"OK", L"ОК", L"OK", L"확인", L"ОК", L"OK", L"موافق", L"ठीक है", L"OK" },
    /* Cancel */             { L"Cancel", L"Cancelar", L"取消", L"Annuler", L"Abbrechen", L"Cancelar", L"キャンセル", L"Отмена", L"Annulla", L"취소", L"Скасувати", L"Hủy", L"إلغاء", L"रद्द करें", L"Anuluj" },
    /* PreserveZoomBetweenImages */ { L"Preserve zoom between images", L"Conservar el zoom entre imágenes", L"切换图像时保留缩放", L"Conserver le zoom entre les images", L"Zoom beim Bildwechsel beibehalten", L"Manter o zoom entre imagens", L"画像切り替え時にズームを維持", L"Сохранять масштаб при смене изображений", L"Mantieni lo zoom tra le immagini", L"이미지 전환 시 확대/축소 유지", L"Зберігати масштаб при зміні зображень", L"Giữ mức thu phóng khi chuyển ảnh", L"الاحتفاظ بالتكبير عند تبديل الصور", L"छवियाँ बदलते समय ज़ूम बनाए रखें", L"Zachowaj powiększenie przy zmianie obrazu" },
    /* PreservePanBetweenImages */ { L"Preserve pan position between images", L"Conservar la posición al cambiar de imagen", L"切换图像时保留平移位置", L"Conserver la position entre les images", L"Bildausschnitt beim Bildwechsel beibehalten", L"Manter a posição ao trocar de imagem", L"画像切り替え時に表示位置を維持", L"Сохранять позицию при смене изображений", L"Mantieni la posizione tra le immagini", L"이미지 전환 시 보기 위치 유지", L"Зберігати позицію при зміні зображень", L"Giữ vị trí xem khi chuyển ảnh", L"الاحتفاظ بموضع العرض عند تبديل الصور", L"छवियाँ बदलते समय दृश्य की स्थिति बनाए रखें", L"Zachowaj pozycję przy zmianie obrazu" },
    /* ShowResizePercentage */ { L"Show percentage in Resize Image", L"Mostrar porcentaje al cambiar tamaño", L"调整图像大小时显示百分比", L"Afficher le pourcentage de redimensionnement", L"Prozentfeld beim Ändern der Bildgröße anzeigen", L"Mostrar porcentagem ao redimensionar", L"画像サイズの変更時に割合を表示", L"Показывать проценты при изменении размера", L"Mostra percentuale nel ridimensionamento", L"이미지 크기 조정 시 백분율 표시", L"Показувати відсоток під час зміни розміру", L"Hiện phần trăm khi đổi kích thước", L"إظهار النسبة المئوية عند تغيير حجم الصورة", L"छवि का आकार बदलते समय प्रतिशत दिखाएँ", L"Pokaż procent przy zmianie rozmiaru" },
    /* ResizePercentage */   { L"Percentage:", L"Porcentaje:", L"百分比：", L"Pourcentage :", L"Prozent:", L"Porcentagem:", L"割合：", L"Проценты:", L"Percentuale:", L"백분율:", L"Відсоток:", L"Phần trăm:", L"النسبة المئوية:", L"प्रतिशत:", L"Procent:" },
    /* CropAspectRatio */     { L"Crop Aspect Ratio", L"Proporción de recorte", L"裁剪宽高比", L"Rapport de recadrage", L"Seitenverhältnis beim Zuschneiden", L"Proporção de recorte", L"トリミングの縦横比", L"Пропорции обрезки", L"Proporzioni di ritaglio", L"자르기 화면 비율", L"Пропорції кадрування", L"Tỷ lệ cắt ảnh", L"نسبة أبعاد القص", L"क्रॉप का पक्षानुपात", L"Proporcje kadrowania" },
    /* FixedCropSize */       { L"Fixed Crop Size", L"Tamaño de recorte fijo", L"固定裁剪尺寸", L"Taille de recadrage fixe", L"Feste Zuschnittgröße", L"Tamanho de recorte fixo", L"固定サイズで切り抜き", L"Фиксированный размер обрезки", L"Dimensioni di ritaglio fisse", L"고정 자르기 크기", L"Фіксований розмір кадрування", L"Kích thước cắt cố định", L"حجم قص ثابت", L"निश्चित क्रॉप आकार", L"Stały rozmiar kadrowania" },
    /* CropFreeform */        { L"Freeform", L"Libre", L"自由裁剪", L"Libre", L"Frei", L"Livre", L"自由", L"Свободная обрезка", L"Libero", L"자유", L"Довільні", L"Tự do", L"حر", L"मुक्त रूप", L"Dowolne" },
    /* CropOriginal */        { L"Original", L"Original", L"原始比例", L"Original", L"Original", L"Original", L"元の比率", L"Исходное", L"Originale", L"원본", L"Оригінал", L"Gốc", L"الأصلي", L"मूल", L"Oryginalne" },
    /* ExitCrop */            { L"Exit Crop Mode", L"Salir del modo de recorte", L"退出裁剪模式", L"Quitter le mode recadrage", L"Zuschneidemodus beenden", L"Sair do modo de recorte", L"トリミングモードを終了", L"Выйти из режима обрезки", L"Esci dalla modalità ritaglio", L"자르기 모드 종료", L"Вийти з режиму кадрування", L"Thoát chế độ cắt ảnh", L"الخروج من وضع القص", L"क्रॉप मोड से बाहर निकलें", L"Wyjdź z trybu kadrowania" },
    /* ShowToolbar */         { L"Show Toolbar", L"Mostrar barra de herramientas", L"显示工具栏", L"Afficher la barre d’outils", L"Symbolleiste anzeigen", L"Mostrar barra de ferramentas", L"ツールバーを表示", L"Показать панель инструментов", L"Mostra barra degli strumenti", L"도구 모음 표시", L"Показати панель інструментів", L"Hiện thanh công cụ", L"إظهار شريط الأدوات", L"टूलबार दिखाएँ", L"Pokaż pasek narzędzi" }
};

static_assert(
    ARRAYSIZE(g_translations) == static_cast<size_t>(StrId::Count),
    "Translation table row count does not match StrId::Count."
    );

inline const wchar_t* Tr(StrId id) {
    return g_translations[static_cast<size_t>(id)][GetCurrentLangIndex()];
}
