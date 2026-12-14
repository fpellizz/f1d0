# kotlinx.serialization: keep generated serializers (the library ships its own rules for most
# cases; these cover @Serializable classes used as Navigation routes).
-keepattributes *Annotation*, InnerClasses
-keep,includedescriptorclasses class io.github.fpellizz.f1d0.**$$serializer { *; }
-keepclassmembers class io.github.fpellizz.f1d0.** {
    *** Companion;
}
-keepclasseswithmembers class io.github.fpellizz.f1d0.** {
    kotlinx.serialization.KSerializer serializer(...);
}

# ML Kit barcode scanning: components are discovered by reflection (Firebase-style registrars);
# without these R8 strips them and BarcodeScanning.getClient() throws a NullPointerException.
-keep class com.google.mlkit.** { *; }
-keep class com.google.android.gms.internal.mlkit_vision_barcode.** { *; }
-keep class com.google.android.gms.internal.mlkit_vision_common.** { *; }
-keep class com.google.android.gms.internal.mlkit_common.** { *; }
-keep class com.google.firebase.components.** { *; }
