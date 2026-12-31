//! The one shape every mirrored C enum in the newer modules takes.

/// Declares an enum that mirrors a C one, with `to_raw` and a `from_raw` that is `None` for a value
/// this crate does not know: a C enum is an open set to a binding (see [`crate::Error::Other`]).
macro_rules! c_enum {
    (
        $(#[$meta:meta])*
        $name:ident: $raw:ident {
            $( $(#[$variant_meta:meta])* $variant:ident = $constant:ident, )+
        }
    ) => {
        $(#[$meta])*
        #[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
        pub enum $name {
            $( $(#[$variant_meta])* $variant, )+
        }

        impl $name {
            #[allow(dead_code)]
            pub(crate) fn to_raw(self) -> iclforge_sys::$raw {
                match self {
                    $( $name::$variant => iclforge_sys::$constant, )+
                }
            }

            #[allow(dead_code)]
            pub(crate) fn from_raw(raw: iclforge_sys::$raw) -> Option<Self> {
                $(
                    if raw == iclforge_sys::$constant {
                        return Some($name::$variant);
                    }
                )+
                None
            }
        }
    };
}
