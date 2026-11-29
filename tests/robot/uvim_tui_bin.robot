*** Settings ***
Resource    uvim_tui.resource
Library     Process

Suite Setup    Setup Uvim Tui
Suite Teardown    Cleanup Uvim Tui
Test Teardown    Stop Uvim

*** Test Cases ***
Binary CLI Opens Directly In Bit View
    ${help} =    Run Process    ${UVIM_BIN}    --help
    Should Be Equal As Integers    ${help.rc}    0
    Should Match Regexp    ${help.stdout}    -b, --bin +Open files in the binary bit editor
    Should Match Regexp    ${help.stdout}    --hex +Open files in the hex editor
    Should Not Contain    ${help.stdout}    --binary
    FOR    ${flag}    IN    -b    --bin
        Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    ${flag}    ${SAMPLE_FILE}
        Expect Text Matching    00000000[ ][ ]01101000 01100101 01101100 01101100 01101111 +│hello +│
        Quit Uvim
    END
    ${removed} =    Run Process    ${UVIM_BIN}    --binary    ${SAMPLE_FILE}
    Should Be Equal As Integers    ${removed.rc}    2
    Should Contain    ${removed.stderr}    unknown option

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
    Expect Text Matching    (?s)Binary Bit Editor.*Shift-H.*Space.*Flip the selected bit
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

Move And Flip Individual Bits Across Bytes
    ${file} =    Set Variable    ${TEMP_DIR}/flip.bin
    ${original} =    Evaluate    bytes([0, 255])
    Create Binary File    ${file}    ${original}
    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    ${SAMPLE_FILE}
    Expect Mode    NORMAL
    Send Keys    :bin flip.bin
    Send Enter
    Expect Text    0x0 bit 7
    Send Keys    H${SPACE}
    Expect Text    10000000 11111111
    Send Keys    ${SPACE}
    Expect Text    00000000 11111111
    Send Keys    L\x1b[108;2u
    Expect Raw Text    \x1b[1;13H\x1b[?25h
    Send Keys    ${SPACE}
    Expect Text    00100000 11111111
    Send Keys    LLLLLL
    Expect Text    0x1 bit 7
    Send Keys    ${SPACE}
    Expect Text    00100000 01111111
    Send Keys    H
    Expect Text    0x0 bit 0
    Send Keys    ${SPACE}
    Expect Text Matching    00100001 01111111 +│![.]
    Send Keys    Lu
    Expect Text Matching    (?s)00100000 01111111.*0x0 bit 0
    Send Ctrl    r
    Expect Text    00100001 01111111
    Send Keys    :w
    Send Enter
    Expect Text    2 bytes written
    Quit Uvim
    ${saved} =    Get Binary File    ${file}
    ${expected} =    Evaluate    bytes([33, 127])
    Should Be Equal    ${saved}    ${expected}
