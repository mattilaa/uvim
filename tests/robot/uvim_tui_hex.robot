*** Settings ***
Resource    uvim_tui.resource

Suite Setup    Setup Uvim Tui
Suite Teardown    Cleanup Uvim Tui
Test Teardown    Stop Uvim

*** Test Cases ***
Binary CLI Shows Spaced Bytes And Bordered ASCII
    ${file} =    Set Variable    ${TEMP_DIR}/raw.bin
    ${bytes} =    Evaluate    bytes([127, 255, 65, 9, 13, 10, 0, 32, 126, 90])
    Create Binary File    ${file}    ${bytes}
    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    --binary    ${file}
    Expect Text Matching    00000000[ ][ ]7F FF 41 09 0D 0A 00 20 7E 5A +│[.][.]A[.][.][.][.] ~Z +│
    Send Keys    :wq
    Send Enter
    Wait For Exit
    ${saved} =    Get Binary File    ${file}
    Should Be Equal    ${saved}    ${bytes}

Hex Command Edits And Saves Raw Bytes
    ${file} =    Set Variable    ${TEMP_DIR}/edit.bin
    ${bytes} =    Evaluate    bytes([65, 13, 10, 0, 255, 9, 32, 90])
    Create Binary File    ${file}    ${bytes}
    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    ${file}
    Expect Mode    NORMAL
    Send Keys    :hex
    Send Enter
    Expect Text Matching    00000000[ ][ ]41 0D 0A 00 FF 09 20 5A +│A[.][.][.][.][.] Z +│
    Send Keys    r42F
    Expect Text    42 F_
    Send Escape
    Expect Text    42 0D 0A
    Send Keys    \t
    Send Keys    i!
    Expect Text    42 21 0D 0A
    Send Escape
    Expect Text    HEX [ASCII]
    Send Keys    u
    Expect Text    42 0D 0A
    Send Ctrl    r
    Expect Text    42 21 0D 0A
    Send Keys    :wq
    Send Enter
    Wait For Exit
    ${saved} =    Get Binary File    ${file}
    ${expected} =    Evaluate    bytes([66, 33, 13, 10, 0, 255, 9, 32, 90])
    Should Be Equal    ${saved}    ${expected}

Hex Opens A Separate Buffer And Keeps Edits After A Failed Save
    ${file} =    Set Variable    ${TEMP_DIR}/new bytes.bin
    Create Binary File    ${file}    ${EMPTY}
    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    ${SAMPLE_FILE}
    Expect Mode    NORMAL
    Send Keys    :hex new bytes.bin
    Send Enter
    Expect Text    HEX [hex]
    Send Keys    i0041
    Expect Text    00 41
    Send Escape
    Expect Text    HEX [hex]
    Send Keys    :w .
    Send Enter
    Expect Text    Cannot write binary file
    Send Keys    :bp
    Send Enter
    Expect Mode    NORMAL
    Send Keys    :bn
    Send Enter
    Expect Text    00 41
    Send Keys    :w
    Send Enter
    Expect Text    2 bytes written
    Quit Uvim
    ${saved} =    Get Binary File    ${file}
    ${expected} =    Evaluate    bytes([0, 65])
    Should Be Equal    ${saved}    ${expected}

Hex Border And ASCII Use Theme Colors
    ${config} =    Set Variable    ${TEMP_DIR}/hex_theme.toml
    Create File    ${config}    [theme.ui]\naccent = "#010203"\ninfo = "#040506"\n[theme.hex]\nmatch_bg = "#101820"\n
    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    --config    ${config}    --binary    ${SAMPLE_FILE}
    Expect Raw Text    \x1b[38;2;1;2;3m│\x1b[38;2;4;5;6m\x1b[48;2;16;24;32mh
    Send Keys    l
    Expect Raw Text    \x1b[38;2;4;5;6mh\x1b[48;2;16;24;32me
    Send Keys    \t
    Expect Raw Text    68 \x1b[48;2;16;24;32m65
    Send Keys    l
    Expect Raw Text    68 65 \x1b[48;2;16;24;32m6C
    Quit Uvim

Hex Cursor Match Contrasts With A Dark Theme In Both Columns
    ${config} =    Set Variable    ${TEMP_DIR}/hex_dark.toml
    Create File    ${config}    [theme.base]\nbg = "#101418"\n
    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    --config    ${config}    --binary    ${SAMPLE_FILE}
    Expect Raw Text    \x1b[48;2;75;78;81mh
    Send Keys    l
    Expect Raw Text    h\x1b[48;2;75;78;81me
    Send Keys    \t
    Expect Raw Text    68 \x1b[48;2;75;78;81m65
    Send Keys    l
    Expect Raw Text    68 65 \x1b[48;2;75;78;81m6C
    Quit Uvim

Hex Cursor Match Is Darker On A Light Theme
    ${config} =    Set Variable    ${TEMP_DIR}/hex_light.toml
    Create File    ${config}    [theme.base]\nbg = "#F0F0F0"\nfg = "#101010"\n
    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    --config    ${config}    --binary    ${SAMPLE_FILE}
    Expect Raw Text    \x1b[48;2;180;180;180mh
    Quit Uvim

Hex Borders Fall Back To Vertical Bars In ASCII Mode
    ${config} =    Set Variable    ${TEMP_DIR}/hex_ascii.toml
    Create File    ${config}    [editor]\nutf8 = false\n
    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    --config    ${config}    --binary    ${SAMPLE_FILE}
    Expect Text Matching    00000000[ ][ ]68 65 6C 6C 6F +[|]hello +[|]
    Quit Uvim

Select Hex From The Command Popup And Toggle Back Safely
    ${file} =    Set Variable    ${TEMP_DIR}/toggle.txt
    ${initial} =    Evaluate    bytes([13, 10]).join([b'hello', b'world'])
    Create Binary File    ${file}    ${initial}
    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    ${file}
    Expect Mode    NORMAL
    Send Keys    :hx
    Expect Text Matching    hex +Toggle hex view for the current buffer
    Send Keys    \t
    Send Enter
    Expect Text    HEX [hex]
    Send Keys    r48
    Expect Text    48 65 6C 6C 6F
    Send Escape
    Expect Text    HEX [hex] [+]
    Send Keys    :hex
    Send Enter
    Expect Text    Save hex edits with :w before returning to text view
    Send Keys    :w
    Send Enter
    Expect Text    12 bytes written
    Send Keys    :hex
    Send Enter
    Expect Text Matching    (?s)Hello.* NORMAL [|]
    Send Keys    :hex
    Send Enter
    Expect Text    48 65 6C 6C 6F 0D 0A 77 6F 72 6C 64
    Quit Uvim
    ${saved} =    Get Binary File    ${file}
    ${expected} =    Evaluate    $initial.capitalize()
    Should Be Equal    ${saved}    ${expected}
