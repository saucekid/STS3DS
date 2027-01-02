package basemod.abstracts; public interface CustomSavable<T> extends CustomSavableRaw { T onSave(); void onLoad(T v); }
