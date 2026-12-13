-- System_Mod_GameCredits.lua
-- Synaptix & Original RF Online Heritage Credits

System_Mod_GameCredits = System_Mod_GameCredits or {}

function System_Mod_GameCredits.Init()
    if type(add_credit) == "function" then
        -- =========================================================
        -- ACT II: SYNAPTIX ENGINE & SECURITY
        -- =========================================================
        add_credit("#3SYNAPTIX GAMEGUARD", "")
        add_credit("#1Developer", "Nyx")
        add_credit("", "")

        -- =========================================================
        -- ACT III: THE HERITAGE OF NOVUS (ORIGINAL RF ONLINE)
        -- =========================================================
        add_credit("#3THE HERITAGE OF NOVUS", "")
        add_credit("#0Rooted in the original world of RF Online", "")
        add_credit("", "")

        add_credit("#3Developed by", "")
        add_credit("#2CCR INC.", "")
        add_credit("", "")

        add_credit("#3Produced by", "")
        add_credit("#2Youn Seok-Ho", "")
        add_credit("", "")

        add_credit("#2Game Design", "")
        add_credit("#1System Design Chief", "Jung Seung Hyun")
        add_credit("#1Lead System Designer", "Choi Young Jun")
        add_credit("#1System Designer", "Shin Hyun Guk")
        add_credit("", "Kim Jung Joon")
        add_credit("", "Kim Do Young")
        add_credit("", "Kim Dae Yun")
        add_credit("", "Kim Jae Hyuk")
        add_credit("", "Kim Jun Yup")
        add_credit("", "")
        add_credit("#1Interface Designer", "Park Jong Hwa")
        add_credit("", "Shin Hye Jung")
        add_credit("", "Kwak Ji Young")
        add_credit("", "")

        add_credit("#2Program", "")
        add_credit("#1Senior Server Programmer", "Lee Doo Hyung")
        add_credit("#1Senior Client Programmer", "Jung Dong Young")
        add_credit("#1Server Programmer", "Lee Hui Kil")
        add_credit("", "Kong Kyung Hoon")
        add_credit("", "Lim Sung Hee")
        add_credit("", "Baek Jin Ho")
        add_credit("", "An Woo Tae")
        add_credit("", "Lee Tae Hee")
        add_credit("", "Lee Hong Ju")
        add_credit("", "Hong Sung Soo")
        add_credit("", "")
        add_credit("#1Client Programmer", "Nam Seung In")
        add_credit("", "Yoo Myung Sik")
        add_credit("", "Lee Kwang Jae")
        add_credit("", "Ju Sae Hong")
        add_credit("", "Hwang Ho Nam")
        add_credit("", "")

        add_credit("#2Graphic Design", "")
        add_credit("#1Art Design Lead", "Kwon Sang")
        add_credit("#1Designer", "Im Chang Sub")
        add_credit("", "Ham Hyun il")
        add_credit("", "")

        add_credit("#1Character Design Lead", "Kim Sung Gon")
        add_credit("#1Designer", "Kim Jung woo")
        add_credit("", "Seo Jung Wook")
        add_credit("", "Lee Chang Hun")
        add_credit("", "Jung Min Young")
        add_credit("", "")

        add_credit("#1Animation Lead", "Lee Myoung Ho")
        add_credit("#1Designer", "Kim Myung Sun")
        add_credit("", "")

        add_credit("#1Scene Lead", "Lee Jae Yong")
        add_credit("#1Designer", "Yu Chang Min")
        add_credit("", "")

        add_credit("#1Effect Lead", "Lee Jong Soon")
        add_credit("#1Designer", "Park Yong Sun")
        add_credit("", "")

        add_credit("#2Project Navigation Team", "")
        add_credit("#1Team Manager", "Kang Sung Hun")
        add_credit("#1Balance Part", "Park Eun Ji")
        add_credit("", "Lee Eun Ju")
        add_credit("#1Update Part", "Ahn Jong Hun")
        add_credit("", "")

        add_credit("#2System Operation Team", "")
        add_credit("", "Jung Jin Su")
        add_credit("", "Park Sung ik")
        add_credit("", "Ku Bon Hun")
        add_credit("", "Kim Jun Yong")
        add_credit("", "")

        -- =========================================================
        -- FINALE: SPECIAL THANKS
        -- =========================================================
        add_credit("#3Special Thanks", "")
        add_credit("", "All CCR Inc. Staff")
        add_credit("", "The Pioneers of Novus")
        add_credit("", "And You!")
        add_credit("", "")
        add_credit("#0Now the paths of Novus could be accessed.", "")
        add_credit("#1RETURN TO A WORLD THAT REMEMBERS", "")
    else
        if Synaptix.DebugMode then print("[System] Warning: add_credit API not available.") end
    end
end
