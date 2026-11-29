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
    Expect Text Matching    00000000[ ][ ]7F FF 41 09 0D 0A 00 20 7E 5A +[|][.][.]A[.][.][.][.] ~Z +[|]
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
    Expect Text Matching    00000000[ ][ ]41 0D 0A 00 FF 09 20 5A +[|]A[.][.][.][.][.] Z +[|]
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
