idf_component_register(SRCS "Motoalerto.c"
                    INCLUDE_DIRS "."
                    PRIV_REQUIRES 
                      ili9488 
                      fdc2214
                      max31855
                    )
