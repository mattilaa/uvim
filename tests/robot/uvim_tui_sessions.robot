*** Settings ***
Library           Process
Resource          uvim_tui.resource
Suite Setup       Check Named Session Support
Test Setup        Set Up Local Sessions
Test Teardown     Clean Up Local Sessions

*** Variables ***
${ORIGINAL_STATE_HOME}    ${NONE}

*** Test Cases ***
Named Session Options Are Advertised
    ${result} =    Run Session Command    --help
    FOR    ${option}    IN    -ns    --newsession    --attach    -s    --sessions    --close
    ...    --updatesessions    --clearsessions
        Should Match Regexp    ${result.stdout}    (?m)(?:^|\\s)${option}(?=,|\\s|$)
    END

Local Session Retains Unsaved Edits After Detach
    Start Local Session    --newsession    primary
    Send Keys    i
    Expect Mode    INSERT
    Send Keys    unsaved-
    Send Escape
    Expect Text    unsaved-hello
    Detach Local Session

    ${listed} =    List Local Sessions    --sessions
    Should Match Regexp    ${listed}    (?m)^primary\\t127\\.0\\.0\\.1:\\d+$
    File Content Should Be    ${SAMPLE_FILE}    hello\n

    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    --attach    primary
    Expect Text    unsaved-hello
    ${refused} =    Run Session Command    --close    primary    expected_rc=1
    Should Contain    ${refused.stderr}    unsaved changes

    Enter Command Mode
    Send Keys    w
    Send Enter
    Expect Mode    NORMAL
    Wait Until Keyword Succeeds    5s    0.1s    File Content Should Be    ${SAMPLE_FILE}    unsaved-hello\n
    Close Local Session    primary
    Wait For Exit
    Session List Should Be Empty

Short New Session Alias Starts A Separate Local Server
    Start Local Session    --newsession    primary
    Detach Local Session
    Start Local Session    -ns    secondary
    Detach Local Session

    ${listed} =    List Local Sessions    --sessions
    ${short_listing} =    List Local Sessions    -s
    Should Be Equal    ${short_listing}    ${listed}
    ${first_port} =    Get Regexp Matches    ${listed}    (?m)^primary\\t127\\.0\\.0\\.1:(\\d+)$    1
    ${second_port} =    Get Regexp Matches    ${listed}    (?m)^secondary\\t127\\.0\\.0\\.1:(\\d+)$    1
    Length Should Be    ${first_port}    1
    Length Should Be    ${second_port}    1
    Should Not Be Equal    ${first_port}[0]    ${second_port}[0]

    Close Local Session    primary
    ${remaining} =    List Local Sessions    -s
    Should Be Equal    ${remaining}    secondary\t127.0.0.1:${second_port}[0]
    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    --attach    secondary
    Expect Text    hello
    Detach Local Session
    Close Local Session    secondary
    Session List Should Be Empty

File Browser Popup Documents Detach
    ${help} =    Run Session Command    --help
    ${has_browser} =    Run Keyword And Return Status    Should Contain    ${help.stdout}    [options] [file|dir]
    Skip If    not ${has_browser}    This uVim build lacks the file browser

    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    --newsession    primary    ${TEMP_DIR}
    Expect Text    sample.txt
    Send Keys    :detach
    Expect Text    Detach and leave the session running
    Send Enter
    Wait For Exit
    Close Local Session    primary
    Session List Should Be Empty

Update Sessions Removes A Killed Server And Keeps A Session With A Killed Client
    Start Local Session    --newsession    primary
    Send Keys    i
    Expect Mode    INSERT
    Send Keys    unsaved-
    Expect Text    unsaved-hello
    Kill Uvim Client

    Start Local Session    --newsession    secondary
    Kill Local Session Server    secondary
    Wait For Exit
    ${size} =    Get File Size    ${TEMP_DIR}/state/uvim/sessions/secondary.session
    Should Be True    ${size} > 0

    ${result} =    Run Session Command    --updatesessions
    Should Be Equal    ${result.stdout}    Removed stale session secondary
    ${after} =    List Local Sessions    -s
    Should Match Regexp    ${after}    ^primary\\t127\\.0\\.0\\.1:\\d+$
    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    --attach    primary
    Expect Text    unsaved-hello
    Send Escape
    Force Quit Uvim
    Session List Should Be Empty

Listing And Attaching Clear Killed Server Records
    Start Local Session    --newsession    primary
    Kill Local Session Server    primary
    Wait For Exit
    Session List Should Be Empty

    Start Local Session    -ns    secondary
    Kill Local Session Server    secondary
    Wait For Exit
    ${failed} =    Run Session Command    --session    secondary    expected_rc=1
    Should Contain    ${failed.stderr}    session server has stopped
    File Should Not Exist    ${TEMP_DIR}/state/uvim/sessions/secondary.session

Clear Sessions Force Closes Dirty Sessions And Removes Stale Entries
    Start Local Session    --newsession    secondary
    Kill Local Session Server    secondary
    Wait For Exit

    Start Local Session    --newsession    primary
    Send Keys    i
    Expect Mode    INSERT
    Send Keys    discarded-
    Expect Text    discarded-hello

    ${result} =    Run Session Command    --clearsessions
    Should Contain    ${result.stdout}    Closed session primary
    Should Contain    ${result.stdout}    Removed stale session secondary
    Wait For Exit
    Session List Should Be Empty
    File Content Should Be    ${SAMPLE_FILE}    hello\n
    Run Session Command    --clearsessions
    Run Session Command    --updatesessions
    Session List Should Be Empty

*** Keywords ***
Check Named Session Support
    ${binary} =    Get Environment Variable    UVIM_BIN    ${CURDIR}/../../build/uvim
    File Should Exist    ${binary}
    ${binary} =    Evaluate    os.path.abspath($binary)    modules=os
    Set Suite Variable    ${UVIM_BIN}    ${binary}
    ${help} =    Run Session Command    --help
    ${supported} =    Run Keyword And Return Status    Should Contain    ${help.stdout}    --newsession
    Skip If    not ${supported}    This uVim build lacks named-session support
    ${parent}    ${name} =    Split Path    ${UVIM_BIN}
    File Should Exist    ${parent}/uvimserver

Set Up Local Sessions
    ${original} =    Evaluate    os.environ.get("XDG_STATE_HOME")    modules=os
    Set Test Variable    ${ORIGINAL_STATE_HOME}    ${original}
    ${tmp} =    Evaluate    tempfile.mkdtemp(prefix="uvim-robot-sessions-")    modules=tempfile
    Set Test Variable    ${TEMP_DIR}    ${tmp}
    Set Environment Variable    XDG_STATE_HOME    ${TEMP_DIR}/state
    Set Test Variable    ${SAMPLE_FILE}    ${TEMP_DIR}/sample.txt
    Create File    ${SAMPLE_FILE}    hello\n

Clean Up Local Sessions
    TRY
        Stop Uvim
        IF    $TEMP_DIR
            FOR    ${name}    IN    primary    secondary
                ${result} =    Run Process    ${UVIM_BIN}    --close    ${name}    timeout=3s    on_timeout=kill
                IF    "unsaved changes" in $result.stderr
                    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    --attach    ${name}
                    Send Escape
                    Force Quit Uvim
                END
            END
        END
    FINALLY
        IF    $ORIGINAL_STATE_HOME is None
            Remove Environment Variable    XDG_STATE_HOME
        ELSE
            Set Environment Variable    XDG_STATE_HOME    ${ORIGINAL_STATE_HOME}
        END
        IF    $TEMP_DIR
            Remove Directory    ${TEMP_DIR}    recursive=true
        END
    END

Run Session Command
    [Arguments]    @{args}    ${expected_rc}=0
    ${result} =    Run Process    ${UVIM_BIN}    @{args}    timeout=10s    on_timeout=kill
    Should Be Equal As Integers    ${result.rc}    ${expected_rc}    ${result.stderr}
    RETURN    ${result}

Start Local Session
    [Arguments]    ${option}    ${name}
    Start Uvim In Dir    ${UVIM_BIN}    ${TEMP_DIR}    ${option}    ${name}    ${SAMPLE_FILE}
    Expect Text    hello

Kill Local Session Server
    [Arguments]    ${name}
    ${processes} =    Run Process    ps    axww    -o    pid\=    -o    command\=
    Should Be Equal As Integers    ${processes.rc}    0    ${processes.stderr}
    ${sample} =    Regexp Escape    ${SAMPLE_FILE}
    ${pids} =    Get Regexp Matches    ${processes.stdout}
    ...    (?m)^[ \t]*(\\d+)[ \t]+[^\\n]*/uvimserver --start-session ${name} [^\\n]* ${sample}$
    ...    1
    Length Should Be    ${pids}    1
    ${result} =    Run Process    kill    -KILL    ${pids}[0]
    Should Be Equal As Integers    ${result.rc}    0    ${result.stderr}

Detach Local Session
    Enter Command Mode
    Send Keys    detach
    Expect Text    Detach and leave the session running
    Send Enter
    Wait For Exit

List Local Sessions
    [Arguments]    ${option}
    ${result} =    Run Session Command    ${option}
    RETURN    ${result.stdout}

Close Local Session
    [Arguments]    ${name}
    ${result} =    Run Session Command    --close    ${name}
    Should Be Equal    ${result.stdout}    Closed session ${name}

Session List Should Be Empty
    ${listed} =    List Local Sessions    -s
    Should Be Equal    ${listed}    No saved sessions.
    ${records} =    List Files In Directory    ${TEMP_DIR}/state/uvim/sessions    *.session
    Should Be Empty    ${records}

File Content Should Be
    [Arguments]    ${path}    ${expected}
    ${actual} =    Get File    ${path}
    Should Be Equal    ${actual}    ${expected}
