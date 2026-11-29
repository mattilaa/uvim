*** Settings ***
Resource    uvim_tui.resource

Suite Setup    Setup Uvim Tui
Suite Teardown    Cleanup Uvim Tui
Test Teardown    Stop Uvim

*** Test Cases ***
Select Binary View And Toggle Back To Text
    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    ${SAMPLE_FILE}
    Expect Mode    NORMAL
    Send Keys    :bi
    Expect Text Matching    bin +Edit bytes as groups of eight bits
    Send Keys    \t
    Send Enter
    Expect Text Matching    00000000[ ][ ]01101000 01100101 01101100 01101100 01101111 +│hello +│
    Send Keys    :help bin
    Send Enter
    Expect Text    Binary Bit Editor
    Send Keys    q
    Expect Text    BIN [bits]
    Send Keys    :bin
    Send Enter
    Expect Mode    NORMAL
    Quit Uvim

Binary And Hex Share Raw Edits And Undo History
    ${file} =    Set Variable    ${TEMP_DIR}/raw bits.bin
    ${original} =    Evaluate    bytes([65, 13, 10, 0, 255])
    Create Binary File    ${file}    ${original}
    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    ${SAMPLE_FILE}
    Expect Mode    NORMAL
    Send Keys    :bin raw bits.bin
    Send Enter
    Expect Text Matching    01000001 00001101 00001010 00000000 11111111 +│A[.][.][.][.] +│
    Send Keys    r01000010210
    Expect Text    01000010 10______
    Send Escape
    Expect Text    01000010 00001101
    Send Keys    :hex
    Send Enter
    Expect Text    42 0D 0A 00 FF
    Send Keys    u
    Expect Text    41 0D 0A 00 FF
    Send Ctrl    r
    Expect Text    42 0D 0A 00 FF
    Send Keys    :bin
    Send Enter
    Expect Text    BIN [bits] [+]
    Send Keys    l
    Send Keys    \t
    Send Keys    i!
    Expect Text Matching    01000010 00100001 00001101 00001010 00000000 11111111 +│B!
    Send Escape
    Expect Text    BIN [ASCII] [+]
    Send Keys    :bin
    Send Enter
    Expect Text    Save binary edits with :w before returning to text view
    Send Keys    :w
    Send Enter
    Expect Text    6 bytes written
    Quit Uvim
    ${saved} =    Get Binary File    ${file}
    ${expected} =    Evaluate    bytes([66, 33, 13, 10, 0, 255])
    Should Be Equal    ${saved}    ${expected}

Binary Reload Keeps The Bit View
    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    ${SAMPLE_FILE}
    Expect Mode    NORMAL
    Send Keys    :bin
    Send Enter
    Expect Text    BIN [bits]
    Send Keys    r11111111
    Expect Text    11111111 01100101
    Send Escape
    Expect Text    BIN [bits] [+]
    Send Keys    :e!%
    Send Enter
    Expect Text Matching    (?s)01101000 01100101.*BIN .bits..*File reloaded from disk
    Quit Uvim
